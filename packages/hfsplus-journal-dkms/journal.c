// SPDX-License-Identifier: GPL-2.0
/*
 * HFS+ journal: replay at mount, and write-ahead logging of metadata.
 *
 * VoltOS addition to the Linux hfsplus driver (fs/hfsplus, v6.18).
 *
 * The on-disk format is Apple's (TN1150, "journal_header" and
 * "block_list_header"): a journal file inside the volume, named by the
 * journal info block, whose first block holds the header and whose other
 * blocks hold transactions.  A transaction is one or more block lists, each a
 * header block followed by the blocks it lists; every listed block is a copy
 * of a metadata block that is to be written to the volume at its block
 * number (a number of journal-header-size blocks).  A transaction counts only
 * once the header's "end" has moved past it, and its blocks reach their
 * place in the volume after that.  So after a crash either the transaction
 * is whole in the journal and is replayed, or it never counted.
 *
 * Writing, from the driver's point of view:
 *  - Metadata (the catalog, extents and attributes B-trees, the allocation
 *    file and the volume header) is never written to the volume by ordinary
 *    writeback: hfsplus_writepages() leaves those pages dirty.
 *  - hfsplus_journal_commit() copies the dirty metadata under the metadata
 *    locks, writes the copy into the journal, moves "end" (the commit point),
 *    writes the copy to the volume and moves "start" up to "end".
 * It runs from sync_fs, fsync, the delayed sync and unmount.  Only metadata
 * is journaled (file data is not), as for macOS's HFS+ journal.
 *
 * Unsupported, and mounted as before (read-only when the journal holds
 * anything): journals on another device, wrapped (HFS+ in HFS) volumes,
 * metadata files whose extents overflow into the extents B-tree.
 */

#include <linux/blkdev.h>
#include <linux/buffer_head.h>
#include <linux/pagemap.h>
#include <linux/pagevec.h>
#include <linux/highmem.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/module.h>
#include <linux/unaligned.h>

#include "hfsplus_fs.h"
#include "hfsplus_raw.h"

#define JNL_MAGIC		0x4a4e4c78	/* 'JNLx' */
#define JNL_ENDIAN		0x12345678
#define JNL_HDR_CKSUM_LEN	44		/* up to sequence_num */
#define JNL_BLHDR_CKSUM_LEN	32		/* block list header + binfo[0] */
#define JNL_BLHDR_CHECK_CKSUMS	0x0001
#define JNL_BLHDR_FIRST		0x0002

/* journal info block flags */
#define JIB_IN_FS		0x00000001
#define JIB_OTHER_DEV		0x00000002
#define JIB_NEED_INIT		0x00000004

#define JNL_IO_CHUNK		(128 * 1024)
#define JNL_MAX_TRANS		(4 * 1024 * 1024)
#define JNL_DEFAULT_BLHDR	4096

struct jnl_header {
	__u32 magic;
	__u32 endian;
	__u64 start;
	__u64 end;
	__u64 size;
	__u32 blhdr_size;
	__u32 checksum;
	__u32 jhdr_size;
	__u32 sequence_num;
} __packed;

struct jnl_blhdr {
	__u16 max_blocks;
	__u16 num_blocks;
	__s32 bytes_used;
	__u32 checksum;
	__s32 flags;
} __packed;

struct jnl_binfo {
	__s64 bnum;
	__s32 bsize;
	__u32 cksum;		/* binfo[0]: the sequence number */
} __packed;

struct hfsplus_jnl {
	struct mutex lock;		/* one commit at a time; guards the rest */
	u64 off;			/* journal start, bytes from partition */
	u64 size;			/* journal size in bytes */
	u32 jhdr_size;
	u32 blhdr_size;
	u32 maxtrans;			/* bytes per transaction */
	u32 jib_blk;			/* the journal info block */
	bool jib_reported;
	bool alloc_reported;
	u32 ncommit;
	u32 seq;
	void *bounce;			/* JNL_IO_CHUNK bytes */
	void *vh_last;			/* the volume header as last committed */
	bool failed;
};

/* One block of a transaction. */
struct jblk {
	u64 bnum;			/* in jhdr_size blocks */
	u32 bsize;
	u32 cksum;
	void *data;
};

struct jtrans {
	struct jblk *blk;
	unsigned int n, cap;
	size_t bytes;
	struct folio **folio;		/* referenced, pending write-back */
	unsigned int nfolio, capfolio;
};

static bool journal_enabled = true;
module_param_named(journal, journal_enabled, bool, 0444);
MODULE_PARM_DESC(journal, "Replay and write the HFS+ journal (default: yes)");

/* For tests: stop after the commit point, so that only replay can finish. */
static bool test_skip_home;
module_param(test_skip_home, bool, 0644);
MODULE_PARM_DESC(test_skip_home, "Test only: leave committed transactions in the journal");

static u32 calc_checksum(const void *p, size_t len)
{
	const u8 *b = p;
	u32 c = 0;
	size_t i;

	for (i = 0; i < len; i++)
		c = (c << 8) ^ (c + b[i]);
	return ~c;
}

static int jnl_rw_part(struct super_block *sb, u64 part_byte, void *buf,
		       size_t len, blk_opf_t opf)
{
	struct hfsplus_sb_info *sbi = HFSPLUS_SB(sb);
	struct hfsplus_jnl *j = sbi->jnl;
	void *bounce = j ? j->bounce : NULL;
	bool own = false;
	int err = 0;

	if (!bounce) {
		bounce = kmalloc(JNL_IO_CHUNK, GFP_KERNEL);
		if (!bounce)
			return -ENOMEM;
		own = true;
	}
	while (len) {
		size_t n = min_t(size_t, len, JNL_IO_CHUNK);
		sector_t sector = sbi->part_start + (part_byte >> 9);

		if ((opf & REQ_OP_MASK) == REQ_OP_WRITE)
			memcpy(bounce, buf, n);
		err = bdev_rw_virt(sb->s_bdev, sector, bounce, n, opf);
		if (err)
			break;
		if ((opf & REQ_OP_MASK) != REQ_OP_WRITE)
			memcpy(buf, bounce, n);
		buf += n;
		part_byte += n;
		len -= n;
	}
	if (own)
		kfree(bounce);
	return err;
}

static void jnl_flush(struct super_block *sb)
{
	if (!test_bit(HFSPLUS_SB_NOBARRIER, &HFSPLUS_SB(sb)->flags))
		blkdev_issue_flush(sb->s_bdev);
}

/* Read from the journal at journal offset *pos, wrapping at its end. */
static int jnl_read(struct super_block *sb, struct hfsplus_jnl *j, u64 *pos,
		    void *buf, size_t len)
{
	while (len) {
		size_t n = min_t(u64, len, j->size - *pos);
		int err = jnl_rw_part(sb, j->off + *pos, buf, n, REQ_OP_READ);

		if (err)
			return err;
		buf += n;
		len -= n;
		*pos += n;
		if (*pos >= j->size)
			*pos = j->jhdr_size;
	}
	return 0;
}

static int jnl_write_header(struct super_block *sb, struct hfsplus_jnl *j,
			    u64 start, u64 end)
{
	struct jnl_header *h;
	void *buf;
	int err;

	buf = kzalloc(j->jhdr_size, GFP_KERNEL);
	if (!buf)
		return -ENOMEM;
	h = buf;
	h->magic = JNL_MAGIC;
	h->endian = JNL_ENDIAN;
	h->start = start;
	h->end = end;
	h->size = j->size;
	h->blhdr_size = j->blhdr_size;
	h->jhdr_size = j->jhdr_size;
	h->sequence_num = j->seq;
	h->checksum = 0;
	h->checksum = calc_checksum(h, JNL_HDR_CKSUM_LEN);
	err = jnl_rw_part(sb, j->off, buf, j->jhdr_size, REQ_OP_WRITE);
	kfree(buf);
	if (!err)
		jnl_flush(sb);
	return err;
}

static int reread_vhdr(struct super_block *sb)
{
	struct hfsplus_sb_info *sbi = HFSPLUS_SB(sb);
	void *data;
	int err;

	err = hfsplus_submit_bio(sb, sbi->part_start + HFSPLUS_VOLHEAD_SECTOR,
				 sbi->s_vhdr_buf, &data, REQ_OP_READ);
	if (!err)
		sbi->s_vhdr = data;
	return err;
}

#define SW16(x) (swap ? swab16(x) : (x))
#define SW32(x) (swap ? swab32(x) : (x))
#define SW64(x) (swap ? swab64(x) : (x))

/*
 * Replay the transactions between start and end into the volume.
 * *replayed says whether anything was written.
 */
static int jnl_replay(struct super_block *sb, struct hfsplus_jnl *j,
		      u64 start, u64 end, bool swap, bool *replayed)
{
	struct hfsplus_sb_info *sbi = HFSPLUS_SB(sb);
	u64 pos = start, vol_bytes = (u64)sbi->sect_count << 9;
	void *hbuf, *dbuf = NULL;
	int err = 0;
	int ntx = 0;

	hbuf = kmalloc(j->blhdr_size, GFP_KERNEL);
	if (!hbuf)
		return -ENOMEM;

	while (pos != end) {
		struct jnl_blhdr *h = hbuf;
		struct jnl_binfo *bi = (void *)(h + 1);
		u32 stored, sum, nblk, maxblk, used;
		u64 dpos, tx_start = pos;
		int i;

		err = jnl_read(sb, j, &pos, hbuf, j->blhdr_size);
		if (err)
			break;
		stored = SW32(h->checksum);
		h->checksum = 0;
		sum = calc_checksum(hbuf, JNL_BLHDR_CKSUM_LEN);
		if (sum != stored) {
			pr_warn("journal: bad block list header at %llu\n",
				tx_start);
			err = -EINVAL;
			break;
		}
		nblk = SW16(h->num_blocks);
		maxblk = SW16(h->max_blocks);
		used = SW32(h->bytes_used);
		if (!nblk || nblk > maxblk ||
		    maxblk > j->blhdr_size / sizeof(*bi) - 1 ||
		    used < (int)j->blhdr_size || used > j->size) {
			pr_warn("journal: bad block list at %llu\n",
				tx_start);
			err = -EINVAL;
			break;
		}

		dpos = pos;
		for (i = 1; i < nblk; i++) {
			s64 bnum = (s64)SW64(bi[i].bnum);
			u32 bsize = SW32(bi[i].bsize);
			u32 cksum = SW32(bi[i].cksum);
			u64 byte;

			if (!bsize || bsize % j->jhdr_size ||
			    bsize > JNL_MAX_TRANS) {
				pr_warn("journal: bad block size %u\n", bsize);
				err = -EINVAL;
				goto done;
			}
			if (!dbuf) {
				dbuf = kvmalloc(JNL_MAX_TRANS, GFP_KERNEL);
				if (!dbuf) {
					err = -ENOMEM;
					goto done;
				}
			}
			err = jnl_read(sb, j, &dpos, dbuf, bsize);
			if (err)
				goto done;
			if (bnum == -1)
				continue;	/* a killed block */
			if ((SW32(h->flags) & JNL_BLHDR_CHECK_CKSUMS) && cksum &&
			    calc_checksum(dbuf, bsize) != cksum) {
				pr_warn("journal: block checksum mismatch at %llu\n",
					tx_start);
				err = -EINVAL;
				goto done;
			}
			if (bnum < 0 || (u64)bnum > vol_bytes / j->jhdr_size) {
				pr_warn("journal: block %lld is outside the volume\n",
					bnum);
				err = -EINVAL;
				goto done;
			}
			byte = (u64)bnum * j->jhdr_size;
			if (byte + bsize > vol_bytes) {
				pr_warn("journal: block %lld is outside the volume\n",
					bnum);
				err = -EINVAL;
				goto done;
			}
			err = jnl_rw_part(sb, byte, dbuf, bsize, REQ_OP_WRITE);
			if (err)
				goto done;
			*replayed = true;
		}
		/* The next block list follows this one and its blocks. */
		pos = tx_start + used;
		if (pos >= j->size)
			pos = (pos % j->size) + j->jhdr_size;
		ntx++;
	}
done:
	if (*replayed)
		jnl_flush(sb);
	pr_info("journal replayed: %d block list(s)\n", ntx);
	kvfree(dbuf);
	kfree(hbuf);
	return err;
}

/*
 * Open the journal of a journaled volume: replay it, and leave the
 * volume ready for journaled writes.  Returns 0 (sbi->jnl set), or an
 * error, in which case the caller mounts the volume read-only as before.
 */
int hfsplus_journal_open(struct super_block *sb)
{
	struct hfsplus_sb_info *sbi = HFSPLUS_SB(sb);
	struct hfsplus_vh *vhdr = sbi->s_vhdr;
	struct hfsplus_jnl *j;
	struct jnl_header *h;
	u32 jib_blk, flags, cksum, stored;
	u64 jib_byte, off, size, start, end;
	void *buf = NULL;
	bool swap = false, replayed = false, need_init;
	int err;

	if (!journal_enabled)
		return -EOPNOTSUPP;
	if (sb_rdonly(sb)) {
		/* Replaying needs writes; a read-only mount keeps the old rules. */
		return -EROFS;
	}
	jib_blk = be32_to_cpu(vhdr->reserved);	/* journalInfoBlock */
	if (!jib_blk || jib_blk >= be32_to_cpu(vhdr->total_blocks)) {
		pr_warn("journal: no journal info block\n");
		return -EINVAL;
	}
	jib_byte = (u64)jib_blk << sbi->alloc_blksz_shift;

	j = kzalloc(sizeof(*j), GFP_KERNEL);
	if (!j)
		return -ENOMEM;
	mutex_init(&j->lock);
	j->bounce = kmalloc(JNL_IO_CHUNK, GFP_KERNEL);
	buf = kzalloc(max_t(u32, 4096, sbi->min_io_size), GFP_KERNEL);
	if (!j->bounce || !buf) {
		err = -ENOMEM;
		goto fail;
	}

	/* The journal info block (180 bytes; the first sector is enough). */
	err = bdev_rw_virt(sb->s_bdev, sbi->part_start + (jib_byte >> 9), buf,
			   max_t(u32, 512, bdev_logical_block_size(sb->s_bdev)),
			   REQ_OP_READ);
	if (err)
		goto fail;
	flags = get_unaligned_be32(buf);
	off = get_unaligned_be64(buf + 36);
	size = get_unaligned_be64(buf + 44);
	need_init = flags & JIB_NEED_INIT;
	if (!(flags & JIB_IN_FS) || (flags & JIB_OTHER_DEV)) {
		pr_warn("journal: the journal is not inside the volume (info block %u: flags %#x)\n",
			jib_blk, flags);
		pr_warn("journal: info block starts %*ph\n", 48, buf);
		err = -EOPNOTSUPP;
		goto fail;
	}
	if (off < jib_byte || (off & 511) || (size & 511) || size < 65536 ||
	    off + size > (u64)sbi->sect_count << 9) {
		pr_warn("journal: bad journal location\n");
		err = -EINVAL;
		goto fail;
	}
	j->off = off;
	j->size = size;
	j->jib_blk = jib_blk;

	if (need_init) {
		j->jhdr_size = max_t(u32, 512, bdev_logical_block_size(sb->s_bdev));
		j->blhdr_size = JNL_DEFAULT_BLHDR;
		j->seq = 1;
		sbi->jnl = j;
		err = jnl_write_header(sb, j, j->jhdr_size, j->jhdr_size);
		if (err)
			goto fail;
		memset(buf, 0, j->jhdr_size);
		/* Clear the "needs initialisation" flag. */
		err = bdev_rw_virt(sb->s_bdev,
				   sbi->part_start + (jib_byte >> 9), buf,
				   j->jhdr_size, REQ_OP_READ);
		if (!err) {
			*(__be32 *)buf = cpu_to_be32(flags & ~JIB_NEED_INIT);
			err = bdev_rw_virt(sb->s_bdev,
					   sbi->part_start + (jib_byte >> 9),
					   buf, j->jhdr_size, REQ_OP_WRITE);
		}
		if (err)
			goto fail;
		jnl_flush(sb);
		goto out;
	}

	err = jnl_rw_part(sb, off, buf, max_t(u32, 512, bdev_logical_block_size(sb->s_bdev)), REQ_OP_READ);
	if (err)
		goto fail;
	h = buf;
	if (h->magic == JNL_MAGIC && h->endian == JNL_ENDIAN) {
		swap = false;
	} else if (h->magic == swab32(JNL_MAGIC) &&
		   h->endian == swab32(JNL_ENDIAN)) {
		swap = true;
	} else {
		pr_warn("journal: bad journal header\n");
		err = -EINVAL;
		goto fail;
	}
	stored = SW32(h->checksum);
	h->checksum = 0;
	cksum = calc_checksum(h, JNL_HDR_CKSUM_LEN);
	if (cksum != stored) {
		pr_warn("journal: bad journal header checksum\n");
		err = -EINVAL;
		goto fail;
	}
	start = SW64(h->start);
	end = SW64(h->end);
	j->jhdr_size = SW32(h->jhdr_size);
	j->blhdr_size = SW32(h->blhdr_size);
	j->seq = SW32(h->sequence_num);
	if (SW64(h->size) != size || j->jhdr_size < 512 ||
	    (j->jhdr_size & (j->jhdr_size - 1)) ||
	    j->jhdr_size < bdev_logical_block_size(sb->s_bdev) ||
	    j->blhdr_size < 2 * sizeof(struct jnl_binfo) ||
	    j->blhdr_size % j->jhdr_size || j->blhdr_size > size / 4) {
		pr_warn("journal: bad journal geometry\n");
		err = -EINVAL;
		goto fail;
	}
	if (start == size)
		start = j->jhdr_size;
	if (end == size)
		end = j->jhdr_size;
	if (start < j->jhdr_size || start >= size || end < j->jhdr_size ||
	    end >= size) {
		pr_warn("journal: bad journal pointers\n");
		err = -EINVAL;
		goto fail;
	}
	sbi->jnl = j;

	if (start != end) {
		err = jnl_replay(sb, j, start, end, swap, &replayed);
		if (err)
			goto fail_jnl;
	}
	/* Empty, and in our own byte order from now on. */
	err = jnl_write_header(sb, j, j->jhdr_size, j->jhdr_size);
	if (err)
		goto fail_jnl;
	if (replayed) {
		/* Replay may have rewritten the volume header. */
		err = reread_vhdr(sb);
		if (err)
			goto fail_jnl;
	}
out:
	j->maxtrans = min_t(u64, JNL_MAX_TRANS, size / 2 - j->jhdr_size);
	if (j->maxtrans < 16 * j->blhdr_size) {
		pr_warn("journal: too small (%llu KiB)\n", size >> 10);
		err = -EINVAL;
		goto fail_jnl;
	}
	j->vh_last = kmemdup(sbi->s_vhdr_buf, hfsplus_min_io_size(sb), GFP_KERNEL);
	if (!j->vh_last) {
		err = -ENOMEM;
		goto fail_jnl;
	}
	kfree(buf);
	pr_info("journal: %llu KiB, block %u/%u bytes, sequence %u\n",
		size >> 10, j->jhdr_size, j->blhdr_size, j->seq);
	return 0;

fail_jnl:
	sbi->jnl = NULL;
fail:
	sbi->jnl = NULL;
	kfree(buf);
	kfree(j->bounce);
	kfree(j->vh_last);
	kfree(j);
	return err;
}

/*
 * Make sure the journal info block and the journal are marked used in the
 * allocation file (mkfs.hfsplus on Linux leaves them free, and files would
 * be written over them).  Call once the allocation file is open.
 */
void hfsplus_journal_claim_blocks(struct super_block *sb)
{
	struct hfsplus_sb_info *sbi = HFSPLUS_SB(sb);
	struct hfsplus_jnl *j = sbi->jnl;
	u32 first, last;
	int n;

	if (!j)
		return;
	first = j->jib_blk;
	last = DIV_ROUND_UP_ULL(j->off + j->size, sbi->alloc_blksz);
	n = hfsplus_block_mark_used(sb, first, last - first);
	if (n < 0)
		pr_warn("journal: cannot claim the journal blocks (%d)\n", n);
	pr_err("journal: blocks %u-%u: %d newly marked used\n", first, last - 1, n);
}

/* Diagnostic: a file must never be given (or free) the journal's blocks. */
void hfsplus_journal_note_alloc(struct super_block *sb, u32 start, u32 len, bool freed)
{
	struct hfsplus_jnl *j = HFSPLUS_SB(sb)->jnl;
	u32 jend;

	if (!j || !j->jib_blk || j->alloc_reported)
		return;
	jend = DIV_ROUND_UP_ULL(j->off + j->size, HFSPLUS_SB(sb)->alloc_blksz);
	if (start < jend && start + len > j->jib_blk) {
		j->alloc_reported = true;
		pr_err("journal: blocks %u+%u %s overlap the journal (%u-%u)\n",
		       start, len, freed ? "freed" : "allocated", j->jib_blk, jend - 1);
		dump_stack_lvl(KERN_ERR);
	}
}

bool hfsplus_journal_usable(struct super_block *sb)
{
	struct hfsplus_jnl *j = HFSPLUS_SB(sb)->jnl;

	return j && !j->failed;
}

void hfsplus_journal_close(struct super_block *sb)
{
	struct hfsplus_sb_info *sbi = HFSPLUS_SB(sb);
	struct hfsplus_jnl *j = sbi->jnl;

	if (!j)
		return;
	sbi->jnl = NULL;
	kfree(j->bounce);
	kfree(j->vh_last);
	kfree(j);
}

bool hfsplus_journal_is_meta(struct inode *inode)
{
	struct hfsplus_sb_info *sbi = HFSPLUS_SB(inode->i_sb);

	return inode->i_mapping->a_ops == &hfsplus_btree_aops ||
	       inode == sbi->alloc_file;
}

/* ---- committing ---------------------------------------------------- */

static int jt_add(struct jtrans *t, u64 bnum, u32 bsize, void *data)
{
	if (t->n == t->cap) {
		unsigned int ncap = t->cap ? t->cap * 2 : 256;
		struct jblk *nb = krealloc_array(t->blk, ncap, sizeof(*nb),
						 GFP_NOFS);

		if (!nb)
			return -ENOMEM;
		t->blk = nb;
		t->cap = ncap;
	}
	t->blk[t->n].bnum = bnum;
	t->blk[t->n].bsize = bsize;
	t->blk[t->n].data = data;
	t->blk[t->n].cksum = calc_checksum(data, bsize);
	t->n++;
	t->bytes += bsize;
	return 0;
}

static int jt_hold(struct jtrans *t, struct folio *folio)
{
	if (t->nfolio == t->capfolio) {
		unsigned int ncap = t->capfolio ? t->capfolio * 2 : 256;
		struct folio **nf = krealloc_array(t->folio, ncap, sizeof(*nf),
						   GFP_NOFS);

		if (!nf)
			return -ENOMEM;
		t->folio = nf;
		t->capfolio = ncap;
	}
	folio_get(folio);
	t->folio[t->nfolio++] = folio;
	return 0;
}

/* Disk block (in sb blocks, as get_block) of a block of a metadata file. */
static int jnl_map(struct inode *inode, sector_t iblock, sector_t *sector)
{
	struct hfsplus_sb_info *sbi = HFSPLUS_SB(inode->i_sb);
	struct hfsplus_inode_info *hip = HFSPLUS_I(inode);
	u32 ablock = iblock >> sbi->fs_shift, dblock, mask;

	if (iblock >= hip->fs_blocks)
		return 1;		/* past the end of the file */
	if (ablock >= hip->first_blocks)
		return -EOPNOTSUPP;	/* extents overflow: not supported */
	dblock = hfsplus_ext_find_block(hip->first_extents, ablock);
	mask = (1 << sbi->fs_shift) - 1;
	*sector = ((sector_t)dblock << sbi->fs_shift) + sbi->blockoffset +
		  (iblock & mask);
	return 0;
}

/*
 * Copy the dirty pages of one metadata file into the transaction and mark
 * them clean (under the metadata locks, so nothing changes meanwhile).
 */
static int jnl_gather_mapping(struct super_block *sb, struct inode *inode,
			      struct jtrans *t, size_t cap)
{
	struct hfsplus_sb_info *sbi = HFSPLUS_SB(sb);
	struct hfsplus_jnl *j = sbi->jnl;
	struct address_space *mapping = inode->i_mapping;
	unsigned int bbits = sb->s_blocksize_bits;
	struct folio_batch fbatch;
	pgoff_t index = 0;
	int err = 0;
	unsigned int i;

	folio_batch_init(&fbatch);
	while (!err && filemap_get_folios_tag(mapping, &index, ULONG_MAX,
					      PAGECACHE_TAG_DIRTY, &fbatch)) {
		for (i = 0; i < folio_batch_count(&fbatch) && !err; i++) {
			struct folio *folio = fbatch.folios[i];
			size_t nblk = folio_size(folio) >> bbits, k;
			sector_t first = folio_pos(folio) >> bbits;
			struct buffer_head *bh;
			void *run = NULL;
			size_t runlen = 0;
			sector_t runsec = 0;
			u64 runbnum = 0;

			folio_lock(folio);
			if (folio->mapping != mapping ||
			    !folio_test_dirty(folio)) {
				folio_unlock(folio);
				continue;
			}
			if (t->bytes + folio_size(folio) + j->blhdr_size * 4 >
			    cap) {
				folio_unlock(folio);
				err = 1;	/* full: the rest next time */
				break;
			}
			for (k = 0; k <= nblk; k++) {
				sector_t sec = 0;
				int m = 1;

				if (k < nblk)
					m = jnl_map(inode, first + k, &sec);
				if (m < 0) {
					err = m;
					kfree(run);
					run = NULL;
					break;
				}
				/* Extend the run, or end it and start another. */
				if (run && m == 0 && sec == runsec + (runlen >> bbits)) {
					void *p = kmap_local_folio(folio, k << bbits);

					memcpy(run + runlen, p, 1 << bbits);
					kunmap_local(p);
					runlen += 1 << bbits;
					continue;
				}
				if (run) {
					err = jt_add(t, runbnum, runlen, run);
					if (err) {
						kfree(run);
						run = NULL;
						break;
					}
					run = NULL;
					runlen = 0;
				}
				if (m == 0) {
					void *p;
					u64 byte = ((u64)sec << bbits) -
						   ((u64)sbi->part_start << 9);

					run = kmalloc(folio_size(folio),
						      GFP_NOFS);
					if (!run) {
						err = -ENOMEM;
						break;
					}
					p = kmap_local_folio(folio, k << bbits);
					memcpy(run, p, 1 << bbits);
					kunmap_local(p);
					runlen = 1 << bbits;
					runsec = sec;
					runbnum = byte / j->jhdr_size;
				}
			}
			if (err) {
				folio_unlock(folio);
				break;
			}
			/* Hold the folio until its blocks are in the volume. */
			err = jt_hold(t, folio);
			if (err) {
				folio_unlock(folio);
				break;
			}
			bh = folio_buffers(folio);
			if (bh) {
				struct buffer_head *b = bh;

				do {
					clear_buffer_dirty(b);
					b = b->b_this_page;
				} while (b != bh);
			}
			folio_clear_dirty_for_io(folio);
			folio_start_writeback(folio);
			folio_unlock(folio);
		}
		folio_batch_release(&fbatch);
		cond_resched();
	}
	return err;
}

static void jt_free(struct jtrans *t)
{
	unsigned int i;

	for (i = 0; i < t->n; i++)
		kfree(t->blk[i].data);
	kfree(t->blk);
	kfree(t->folio);
}

static void jt_done_folios(struct jtrans *t, bool ok)
{
	unsigned int i;

	for (i = 0; i < t->nfolio; i++) {
		struct folio *folio = t->folio[i];

		if (!ok) {
			/* Not written: dirty again, so a later commit retries. */
			folio_mark_dirty(folio);
		}
		folio_end_writeback(folio);
		folio_put(folio);
	}
	t->nfolio = 0;
}

/* Journal and write out one gathered transaction. */
static int jnl_write_trans(struct super_block *sb, struct jtrans *t)
{
	struct hfsplus_sb_info *sbi = HFSPLUS_SB(sb);
	struct hfsplus_jnl *j = sbi->jnl;
	u32 per = j->blhdr_size / sizeof(struct jnl_binfo) - 2;
	size_t total = 0, pos = 0;
	unsigned int i, g, ngroups = DIV_ROUND_UP(t->n, per);
	u8 *buf;
	u64 end;
	int err;

	total = (size_t)ngroups * j->blhdr_size + t->bytes;
	if (total + j->jhdr_size >= j->size) {
		pr_err("journal: transaction of %zu bytes (%u blocks) does not fit the %llu byte journal\n",
		       total, t->n, j->size);
		return -ENOSPC;
	}
	buf = kvzalloc(total, GFP_NOFS);
	if (!buf)
		return -ENOMEM;

	j->seq++;
	for (g = 0, i = 0; g < ngroups; g++) {
		struct jnl_blhdr *h = (void *)(buf + pos);
		struct jnl_binfo *bi = (void *)(h + 1);
		size_t used = j->blhdr_size;
		unsigned int c = min(per, t->n - i), x;

		h->max_blocks = per + 1;
		h->num_blocks = c + 1;
		h->flags = JNL_BLHDR_CHECK_CKSUMS | (g ? 0 : JNL_BLHDR_FIRST);
		bi[0].bnum = 0;
		bi[0].bsize = 0;
		bi[0].cksum = j->seq;
		for (x = 0; x < c; x++, i++) {
			struct jblk *b = &t->blk[i];

			bi[x + 1].bnum = b->bnum;
			bi[x + 1].bsize = b->bsize;
			bi[x + 1].cksum = b->cksum;
			memcpy(buf + pos + used, b->data, b->bsize);
			used += b->bsize;
		}
		h->bytes_used = used;
		h->checksum = 0;
		h->checksum = calc_checksum(h, JNL_BLHDR_CKSUM_LEN);
		pos += used;
	}

	/* 1. The transaction into the journal, 2. then "end" moves: committed. */
	err = jnl_rw_part(sb, j->off + j->jhdr_size, buf, total, REQ_OP_WRITE);
	kvfree(buf);
	if (err)
		return err;
	jnl_flush(sb);
	end = j->jhdr_size + total;
	err = jnl_write_header(sb, j, j->jhdr_size, end);
	if (err)
		return err;

	if (test_skip_home) {
		pr_warn("journal: test mode: transaction committed, blocks not written\n");
		j->failed = true;
		jt_done_folios(t, true);
		return 0;
	}

	/* 3. The blocks to their place in the volume. */
	for (i = 0; i < t->n; i++) {
		struct jblk *b = &t->blk[i];

		err = jnl_rw_part(sb, b->bnum * j->jhdr_size, b->data,
				  b->bsize, REQ_OP_WRITE);
		if (err) {
			/* Committed, so replay at the next mount completes it. */
			j->failed = true;
			return err;
		}
	}
	jnl_flush(sb);
	jt_done_folios(t, true);

	/* 4. Done: the journal is empty again. */
	err = jnl_write_header(sb, j, j->jhdr_size, j->jhdr_size);
	if (err)
		j->failed = true;
	return err;
}

/* Diagnostic: the journal info block must stay what mkfs made it. */
static void jnl_check_jib(struct super_block *sb, struct hfsplus_jnl *j)
{
	struct hfsplus_sb_info *sbi = HFSPLUS_SB(sb);
	u32 io = max_t(u32, 512, bdev_logical_block_size(sb->s_bdev));
	u8 *b;

	if (j->jib_reported)
		return;
	b = kmalloc(io, GFP_NOFS);
	if (!b)
		return;
	if (!bdev_rw_virt(sb->s_bdev, sbi->part_start +
			  (((u64)j->jib_blk << sbi->alloc_blksz_shift) >> 9),
			  b, io, REQ_OP_READ) &&
	    get_unaligned_be32(b) > 7) {
		j->jib_reported = true;
		pr_err("journal: info block %u overwritten after %u commits: %*ph\n",
		       j->jib_blk, j->ncommit, 16, b);
	}
	kfree(b);
}

/*
 * Write the dirty metadata and the volume header through the journal.
 * Called from sync_fs, fsync, the delayed sync and unmount.
 */
int hfsplus_journal_commit(struct super_block *sb)
{
	struct hfsplus_sb_info *sbi = HFSPLUS_SB(sb);
	struct hfsplus_jnl *j = sbi->jnl;
	struct hfsplus_vh *vhdr;
	int rounds, err = 0;

	if (!j)
		return 0;
	if (sb_rdonly(sb))
		return 0;
	mutex_lock(&j->lock);
	if (j->failed) {
		err = -EIO;
		goto out;
	}

	for (rounds = 0; rounds < 64; rounds++) {
		struct jtrans t = {};
		int full = 0, gerr = 0;
		bool write_backup = false;
		void *vbuf = NULL;
		struct inode *meta[4];
		int m;

		/* The metadata locks, in the order the driver nests them. */
		mutex_lock(&sbi->vh_mutex);
		mutex_lock_nested(&sbi->cat_tree->tree_lock,
				  hfsplus_btree_lock_class(sbi->cat_tree));
		mutex_lock_nested(&sbi->ext_tree->tree_lock,
				  hfsplus_btree_lock_class(sbi->ext_tree));
		if (sbi->attr_tree)
			mutex_lock_nested(&sbi->attr_tree->tree_lock,
					  hfsplus_btree_lock_class(sbi->attr_tree));
		mutex_lock(&sbi->alloc_mutex);

		meta[0] = sbi->cat_tree->inode;
		meta[1] = sbi->ext_tree->inode;
		meta[2] = sbi->attr_tree ? sbi->attr_tree->inode : NULL;
		meta[3] = sbi->alloc_file;
		for (m = 0; m < 4 && !gerr; m++) {
			if (!meta[m])
				continue;
			gerr = jnl_gather_mapping(sb, meta[m], &t,
						  j->maxtrans);
			if (gerr == 1) {
				full = 1;
				gerr = 0;
				break;
			}
		}

		/* The volume header, as sync_fs updates it. */
		vhdr = sbi->s_vhdr;
		/* The header goes with the last round only. */
		if (!gerr && !full) {
			u32 io = hfsplus_min_io_size(sb);
			u64 byte = ((u64)(sbi->part_start +
					  HFSPLUS_VOLHEAD_SECTOR) << 9) -
				   ((u64)sbi->part_start << 9);
			u64 aligned = byte & ~((u64)io - 1);

			vhdr->free_blocks = cpu_to_be32(sbi->free_blocks);
			vhdr->next_cnid = cpu_to_be32(sbi->next_cnid);
			vhdr->folder_count = cpu_to_be32(sbi->folder_count);
			vhdr->file_count = cpu_to_be32(sbi->file_count);
			if (test_and_clear_bit(HFSPLUS_SB_WRITEBACKUP,
					       &sbi->flags)) {
				memcpy(sbi->s_backup_vhdr, sbi->s_vhdr,
				       sizeof(*sbi->s_vhdr));
				write_backup = true;
			}
			/* Only a changed header (or one with other metadata). */
			if (t.n || memcmp(j->vh_last, sbi->s_vhdr_buf, io)) {
				vbuf = kmemdup(sbi->s_vhdr_buf, io, GFP_NOFS);
				if (!vbuf)
					gerr = -ENOMEM;
				else {
					gerr = jt_add(&t, aligned / j->jhdr_size,
						      io, vbuf);
					if (gerr) {
						kfree(vbuf);
						vbuf = NULL;
					}
				}
			}
		}
		mutex_unlock(&sbi->alloc_mutex);
		if (sbi->attr_tree)
			mutex_unlock(&sbi->attr_tree->tree_lock);
		mutex_unlock(&sbi->ext_tree->tree_lock);
		mutex_unlock(&sbi->cat_tree->tree_lock);
		mutex_unlock(&sbi->vh_mutex);

		if (gerr) {
			pr_err("journal: cannot gather metadata (%d)\n", gerr);
			jt_done_folios(&t, false);
			jt_free(&t);
			err = gerr;
			break;
		}
		if (!t.n) {
			jt_free(&t);
			if (full) {
				pr_err("journal: a metadata page does not fit a transaction (journal %llu, max %u, header %u, block %u)\n",
				       j->size, j->maxtrans, j->blhdr_size,
				       sb->s_blocksize);
				err = -ENOSPC;
				j->failed = true;
				sb->s_flags |= SB_RDONLY;
			}
			break;
		}
		err = jnl_write_trans(sb, &t);
		if (err) {
			pr_err("journal: commit failed (%d); the volume is read-only now\n",
			       err);
			j->failed = true;
			jt_done_folios(&t, false);
			jt_free(&t);
			sb->s_flags |= SB_RDONLY;
			break;
		}
		if (vbuf)
			memcpy(j->vh_last, vbuf, hfsplus_min_io_size(sb));
		if (write_backup) {
			/* The backup volume header is not journaled. */
			int e2 = hfsplus_submit_bio(sb, sbi->part_start +
					sbi->sect_count - 2,
					sbi->s_backup_vhdr_buf, NULL,
					REQ_OP_WRITE);
			if (e2)
				err = e2;
		}
		jt_free(&t);
		j->ncommit++;
		jnl_check_jib(sb, j);
		if (!full)
			break;
	}
out:
	mutex_unlock(&j->lock);
	return err;
}
