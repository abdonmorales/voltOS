/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 8 -*- */
/* gdu-udisks2.c
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public License
 * as published by the Free Software Foundation; either version 2 of
 * the License, or (at your option) any later version.
 */

#include "config.h"
#include <glib/gi18n-lib.h>

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <gio/gunixfdlist.h>

#include "gdu-pool.h"
#include "gdu-device.h"
#include "gdu-private.h"
#include "gdu-error.h"
#include "gdu-udisks2.h"

/* ---------------------------------------------------------------------------------------------------- */
/* DeviceProperties: freeing and comparing */

typedef enum {
        FIELD_INT,
        FIELD_INT64,
        FIELD_DOUBLE,
        FIELD_STRING,
        FIELD_STRV
} FieldType;

typedef struct {
        FieldType type;
        gsize offset;
} Field;

#define FIELD(type, name) { FIELD_##type, G_STRUCT_OFFSET (DeviceProperties, name) }

/* All members except for job_* */
static const Field fields[] = {
        FIELD (STRING, native_path),
        FIELD (INT64, device_detection_time),
        FIELD (INT64, device_media_detection_time),
        FIELD (INT64, device_major),
        FIELD (INT64, device_minor),
        FIELD (STRING, device_file),
        FIELD (STRING, device_file_presentation),
        FIELD (STRV, device_file_by_id),
        FIELD (STRV, device_file_by_path),
        FIELD (INT, device_is_system_internal),
        FIELD (INT, device_is_partition),
        FIELD (INT, device_is_partition_table),
        FIELD (INT, device_is_removable),
        FIELD (INT, device_is_media_available),
        FIELD (INT, device_is_media_change_detected),
        FIELD (INT, device_is_media_change_detection_polling),
        FIELD (INT, device_is_media_change_detection_inhibitable),
        FIELD (INT, device_is_media_change_detection_inhibited),
        FIELD (INT, device_is_read_only),
        FIELD (INT, device_is_drive),
        FIELD (INT, device_is_optical_disc),
        FIELD (INT, device_is_luks),
        FIELD (INT, device_is_luks_cleartext),
        FIELD (INT, device_is_mounted),
        FIELD (INT, device_is_linux_md_component),
        FIELD (INT, device_is_linux_md),
        FIELD (INT, device_is_linux_lvm2_lv),
        FIELD (INT, device_is_linux_lvm2_pv),
        FIELD (INT, device_is_linux_dmmp),
        FIELD (INT, device_is_linux_dmmp_component),
        FIELD (INT, device_is_linux_loop),
        FIELD (STRV, device_mount_paths),
        FIELD (INT, device_mounted_by_uid),
        FIELD (INT, device_presentation_hide),
        FIELD (INT, device_presentation_nopolicy),
        FIELD (STRING, device_presentation_name),
        FIELD (STRING, device_presentation_icon_name),
        FIELD (INT64, device_size),
        FIELD (INT64, device_block_size),
        FIELD (STRING, id_usage),
        FIELD (STRING, id_type),
        FIELD (STRING, id_version),
        FIELD (STRING, id_uuid),
        FIELD (STRING, id_label),
        FIELD (STRING, partition_slave),
        FIELD (STRING, partition_scheme),
        FIELD (INT, partition_number),
        FIELD (STRING, partition_type),
        FIELD (STRING, partition_label),
        FIELD (STRING, partition_uuid),
        FIELD (STRV, partition_flags),
        FIELD (INT64, partition_offset),
        FIELD (INT64, partition_size),
        FIELD (INT64, partition_alignment_offset),
        FIELD (STRING, partition_table_scheme),
        FIELD (INT, partition_table_count),
        FIELD (STRING, luks_holder),
        FIELD (STRING, luks_cleartext_slave),
        FIELD (INT, luks_cleartext_unlocked_by_uid),
        FIELD (STRING, drive_vendor),
        FIELD (STRING, drive_model),
        FIELD (STRING, drive_revision),
        FIELD (STRING, drive_serial),
        FIELD (STRING, drive_wwn),
        FIELD (STRING, drive_connection_interface),
        FIELD (INT64, drive_connection_speed),
        FIELD (STRV, drive_media_compatibility),
        FIELD (STRING, drive_media),
        FIELD (INT, drive_is_media_ejectable),
        FIELD (INT, drive_can_detach),
        FIELD (INT, drive_can_spindown),
        FIELD (INT, drive_is_rotational),
        FIELD (INT, drive_rotation_rate),
        FIELD (STRING, drive_write_cache),
        FIELD (STRING, drive_adapter),
        FIELD (STRV, drive_ports),
        FIELD (STRV, drive_similar_devices),
        FIELD (INT, optical_disc_is_blank),
        FIELD (INT, optical_disc_is_appendable),
        FIELD (INT, optical_disc_is_closed),
        FIELD (INT, optical_disc_num_tracks),
        FIELD (INT, optical_disc_num_audio_tracks),
        FIELD (INT, optical_disc_num_sessions),
        FIELD (INT, drive_ata_smart_is_available),
        FIELD (INT64, drive_ata_smart_time_collected),
        FIELD (STRING, drive_ata_smart_status),
        FIELD (INT, drive_ata_smart_is_failing),
        FIELD (INT64, drive_ata_smart_num_bad_sectors),
        FIELD (INT64, drive_ata_smart_power_on_seconds),
        FIELD (DOUBLE, drive_ata_smart_temperature),
        FIELD (STRING, drive_ata_smart_selftest_status),
        FIELD (STRING, linux_md_component_level),
        FIELD (INT, linux_md_component_position),
        FIELD (INT, linux_md_component_num_raid_devices),
        FIELD (STRING, linux_md_component_uuid),
        FIELD (STRING, linux_md_component_home_host),
        FIELD (STRING, linux_md_component_name),
        FIELD (STRING, linux_md_component_version),
        FIELD (STRING, linux_md_component_holder),
        FIELD (STRV, linux_md_component_state),
        FIELD (STRING, linux_md_state),
        FIELD (STRING, linux_md_level),
        FIELD (INT, linux_md_num_raid_devices),
        FIELD (STRING, linux_md_uuid),
        FIELD (STRING, linux_md_home_host),
        FIELD (STRING, linux_md_name),
        FIELD (STRING, linux_md_version),
        FIELD (STRV, linux_md_slaves),
        FIELD (INT, linux_md_is_degraded),
        FIELD (STRING, linux_md_sync_action),
        FIELD (DOUBLE, linux_md_sync_percentage),
        FIELD (INT64, linux_md_sync_speed),
        FIELD (STRING, linux_lvm2_lv_name),
        FIELD (STRING, linux_lvm2_lv_uuid),
        FIELD (STRING, linux_lvm2_lv_group_name),
        FIELD (STRING, linux_lvm2_lv_group_uuid),
        FIELD (STRING, linux_lvm2_pv_uuid),
        FIELD (INT, linux_lvm2_pv_num_metadata_areas),
        FIELD (STRING, linux_lvm2_pv_group_name),
        FIELD (STRING, linux_lvm2_pv_group_uuid),
        FIELD (INT64, linux_lvm2_pv_group_size),
        FIELD (INT64, linux_lvm2_pv_group_unallocated_size),
        FIELD (INT64, linux_lvm2_pv_group_sequence_number),
        FIELD (INT64, linux_lvm2_pv_group_extent_size),
        FIELD (STRV, linux_lvm2_pv_group_physical_volumes),
        FIELD (STRV, linux_lvm2_pv_group_logical_volumes),
        FIELD (STRING, linux_dmmp_component_holder),
        FIELD (STRING, linux_dmmp_name),
        FIELD (STRV, linux_dmmp_slaves),
        FIELD (STRING, linux_dmmp_parameters),
        FIELD (STRING, linux_loop_filename),
};

static gboolean
strv_equal (gchar **a, gchar **b)
{
        guint n;

        if (a == NULL || b == NULL)
                return a == b;
        for (n = 0; a[n] != NULL && b[n] != NULL; n++) {
                if (strcmp (a[n], b[n]) != 0)
                        return FALSE;
        }
        return a[n] == b[n];
}

void
_gdu_ud_device_properties_free (DeviceProperties *props)
{
        guint n;

        for (n = 0; n < G_N_ELEMENTS (fields); n++) {
                gpointer p = G_STRUCT_MEMBER_P (props, fields[n].offset);

                if (fields[n].type == FIELD_STRING)
                        g_free (*(gchar **) p);
                else if (fields[n].type == FIELD_STRV)
                        g_strfreev (*(gchar ***) p);
        }
        g_free (props->job_id);
        g_free (props);
}

gboolean
_gdu_ud_device_properties_equal (const DeviceProperties *a,
                                 const DeviceProperties *b)
{
        guint n;

        for (n = 0; n < G_N_ELEMENTS (fields); n++) {
                gconstpointer pa = G_STRUCT_MEMBER_P (a, fields[n].offset);
                gconstpointer pb = G_STRUCT_MEMBER_P (b, fields[n].offset);
                gboolean equal = FALSE;

                switch (fields[n].type) {
                case FIELD_INT:
                        equal = *(const gint *) pa == *(const gint *) pb;
                        break;
                case FIELD_INT64:
                        equal = *(const gint64 *) pa == *(const gint64 *) pb;
                        break;
                case FIELD_DOUBLE:
                        equal = *(const gdouble *) pa == *(const gdouble *) pb;
                        break;
                case FIELD_STRING:
                        equal = g_strcmp0 (*(gchar * const *) pa, *(gchar * const *) pb) == 0;
                        break;
                case FIELD_STRV:
                        equal = strv_equal (*(gchar ** const *) pa, *(gchar ** const *) pb);
                        break;
                }
                if (!equal)
                        return FALSE;
        }
        return TRUE;
}

gboolean
_gdu_ud_device_job_equal (const DeviceProperties *a,
                          const DeviceProperties *b)
{
        return a->job_in_progress == b->job_in_progress &&
                g_strcmp0 (a->job_id, b->job_id) == 0 &&
                a->job_initiated_by_uid == b->job_initiated_by_uid &&
                a->job_is_cancellable == b->job_is_cancellable &&
                a->job_percentage == b->job_percentage;
}

/* ---------------------------------------------------------------------------------------------------- */
/* Snapshot of the objects that udisks exports */

struct _GduUdSnapshot
{
        GList *objects;

        GHashTable *path_to_object;             /* object path -> UDisksObject */
        GHashTable *path_to_job;                /* path of the object it is about -> UDisksJob */
        GHashTable *mdraid_to_block;            /* MDRaid path -> path of the array's block device */
        GPtrArray  *devices;
};

static gboolean
is_set (const gchar *object_path)
{
        return object_path != NULL && *object_path != '\0' && strcmp (object_path, "/") != 0;
}

static gpointer
lookup (GHashTable *table, const gchar *object_path)
{
        return is_set (object_path) ? g_hash_table_lookup (table, object_path) : NULL;
}

GduUdSnapshot *
_gdu_ud_snapshot_new (UDisksClient *client)
{
        GduUdSnapshot *s;
        GList *l;

        s = g_new0 (GduUdSnapshot, 1);
        s->objects = g_dbus_object_manager_get_objects (udisks_client_get_object_manager (client));
        s->path_to_object = g_hash_table_new (g_str_hash, g_str_equal);
        s->path_to_job = g_hash_table_new (g_str_hash, g_str_equal);
        s->mdraid_to_block = g_hash_table_new (g_str_hash, g_str_equal);
        s->devices = g_ptr_array_new ();

        for (l = s->objects; l != NULL; l = l->next) {
                UDisksObject *object = UDISKS_OBJECT (l->data);
                const gchar *path = g_dbus_object_get_object_path (G_DBUS_OBJECT (object));
                UDisksBlock *block = udisks_object_peek_block (object);
                UDisksJob *job = udisks_object_peek_job (object);

                g_hash_table_insert (s->path_to_object, (gpointer) path, object);

                if (block != NULL) {
                        /* the partitions of an array point to it too */
                        if (is_set (udisks_block_get_mdraid (block)) && udisks_object_peek_partition (object) == NULL)
                                g_hash_table_insert (s->mdraid_to_block,
                                                     (gpointer) udisks_block_get_mdraid (block),
                                                     (gpointer) path);

                        /* The kernel has a number of unused loop and network block devices around; a
                         * drive without a medium has a size of 0 too, but it has a Drive object.
                         */
                        if (udisks_block_get_size (block) > 0 || is_set (udisks_block_get_drive (block)))
                                g_ptr_array_add (s->devices, (gpointer) path);
                }

                if (job != NULL) {
                        const gchar * const *about = udisks_job_get_objects (job);
                        guint n;

                        for (n = 0; about != NULL && about[n] != NULL; n++)
                                g_hash_table_insert (s->path_to_job, (gpointer) about[n], job);
                }
        }

        return s;
}

void
_gdu_ud_snapshot_free (GduUdSnapshot *s)
{
        g_hash_table_unref (s->path_to_object);
        g_hash_table_unref (s->path_to_job);
        g_hash_table_unref (s->mdraid_to_block);
        g_ptr_array_unref (s->devices);
        g_list_free_full (s->objects, g_object_unref);
        g_free (s);
}

GPtrArray *
_gdu_ud_snapshot_get_devices (GduUdSnapshot *s)
{
        return s->devices;
}

/* ---------------------------------------------------------------------------------------------------- */
/* Filling in DeviceProperties */

static gchar *
dup_str (const gchar *s)
{
        return g_strdup (s != NULL ? s : "");
}

static gchar *
dup_path (const gchar *s)
{
        return g_strdup (is_set (s) ? s : "/");
}

static gchar **
empty_strv (void)
{
        return g_new0 (gchar *, 1);
}

static gchar *
get_partition_scheme (UDisksPartitionTable *table)
{
        const gchar *type = udisks_partition_table_get_type_ (table);

        if (g_strcmp0 (type, "dos") == 0)
                return g_strdup ("mbr");
        return dup_str (type);
}

static gint
ptr_str_compare (gconstpointer a, gconstpointer b)
{
        return strcmp (*(const gchar * const *) a, *(const gchar * const *) b);
}

/* Takes ownership of the array of newly-allocated strings */
static gchar **
ptr_array_to_strv (GPtrArray *a, gboolean sort)
{
        if (sort)
                g_ptr_array_sort (a, ptr_str_compare);
        g_ptr_array_add (a, NULL);
        return (gchar **) g_ptr_array_free (a, FALSE);
}

static void
fill_links (DeviceProperties *props, UDisksBlock *block)
{
        const gchar * const *links = udisks_block_get_symlinks (block);
        GPtrArray *by_id = g_ptr_array_new ();
        GPtrArray *by_path = g_ptr_array_new ();
        guint n;

        for (n = 0; links != NULL && links[n] != NULL; n++) {
                if (g_str_has_prefix (links[n], "/dev/disk/by-id/"))
                        g_ptr_array_add (by_id, g_strdup (links[n]));
                else if (g_str_has_prefix (links[n], "/dev/disk/by-path/"))
                        g_ptr_array_add (by_path, g_strdup (links[n]));
        }
        props->device_file_by_id = ptr_array_to_strv (by_id, TRUE);
        props->device_file_by_path = ptr_array_to_strv (by_path, TRUE);
}

static void
fill_partition (DeviceProperties *props, GduUdSnapshot *s, UDisksObject *object)
{
        UDisksPartition *partition = udisks_object_peek_partition (object);
        UDisksPartitionTable *table = udisks_object_peek_partition_table (object);
        UDisksObject *table_object;
        GPtrArray *flags;
        guint64 f;

        if (table != NULL) {
                const gchar * const *partitions = udisks_partition_table_get_partitions (table);

                props->device_is_partition_table = TRUE;
                props->partition_table_scheme = get_partition_scheme (table);
                props->partition_table_count = partitions != NULL ? g_strv_length ((gchar **) partitions) : 0;
        } else {
                props->partition_table_scheme = g_strdup ("");
        }

        flags = g_ptr_array_new ();

        if (partition == NULL) {
                props->partition_slave = g_strdup ("/");
                props->partition_scheme = g_strdup ("");
                props->partition_type = g_strdup ("");
                props->partition_label = g_strdup ("");
                props->partition_uuid = g_strdup ("");
                goto out;
        }

        props->device_is_partition = TRUE;
        props->partition_slave = dup_path (udisks_partition_get_table (partition));
        props->partition_number = udisks_partition_get_number (partition);
        props->partition_label = dup_str (udisks_partition_get_name (partition));
        props->partition_uuid = dup_str (udisks_partition_get_uuid (partition));
        props->partition_offset = udisks_partition_get_offset (partition);
        props->partition_size = udisks_partition_get_size (partition);

        table_object = lookup (s->path_to_object, props->partition_slave);
        table = table_object != NULL ? udisks_object_peek_partition_table (table_object) : NULL;
        props->partition_scheme = table != NULL ? get_partition_scheme (table) : g_strdup ("");

        f = udisks_partition_get_flags (partition);
        if (strcmp (props->partition_scheme, "gpt") == 0) {
                /* the rest of the library has the GUIDs in upper case */
                props->partition_type = g_ascii_strup (udisks_partition_get_type_ (partition) != NULL ?
                                                       udisks_partition_get_type_ (partition) : "", -1);
                if (f & 1)
                        g_ptr_array_add (flags, g_strdup ("required"));
        } else if (strcmp (props->partition_scheme, "mbr") == 0) {
                props->partition_type = g_strdup_printf ("0x%02x",
                                                         (guint) strtoul (udisks_partition_get_type_ (partition) != NULL ?
                                                                          udisks_partition_get_type_ (partition) : "0",
                                                                          NULL, 0));
                if (f & 0x80)
                        g_ptr_array_add (flags, g_strdup ("boot"));
        } else {
                props->partition_type = dup_str (udisks_partition_get_type_ (partition));
        }
 out:
        props->partition_flags = ptr_array_to_strv (flags, FALSE);
}

static void
fill_luks (DeviceProperties *props, GduUdSnapshot *s, UDisksObject *object, UDisksBlock *block)
{
        UDisksEncrypted *encrypted = udisks_object_peek_encrypted (object);

        if (encrypted != NULL) {
                const gchar *cleartext = udisks_encrypted_get_cleartext_device (encrypted);

                props->device_is_luks = TRUE;
                if (is_set (cleartext) && lookup (s->path_to_object, cleartext) != NULL)
                        props->luks_holder = g_strdup (cleartext);
        }
        if (props->luks_holder == NULL)
                props->luks_holder = g_strdup ("/");

        props->luks_cleartext_slave = dup_path (udisks_block_get_crypto_backing_device (block));
        props->device_is_luks_cleartext =
                lookup (s->path_to_object, props->luks_cleartext_slave) != NULL;
}

/* What libatasmart, and so udisks 1, made of the figures */
static const gchar *
get_smart_status (UDisksDriveAta *ata, guint64 size)
{
        gint64 bad = udisks_drive_ata_get_smart_num_bad_sectors (ata);
        guint64 sectors = size / 512;
        gint64 many = 0;

        if (udisks_drive_ata_get_smart_updated (ata) == 0)
                return "";
        if (udisks_drive_ata_get_smart_failing (ata))
                return "BAD_STATUS";

        while (sectors > 1) {
                sectors >>= 1;
                many += 1024;
        }
        if (many > 0 && bad >= many)
                return "BAD_SECTOR_MANY";
        if (udisks_drive_ata_get_smart_num_attributes_failing (ata) > 0)
                return "BAD_ATTRIBUTE_NOW";
        if (bad > 0)
                return "BAD_SECTOR";
        if (udisks_drive_ata_get_smart_num_attributes_failed_in_the_past (ata) > 0)
                return "BAD_ATTRIBUTE_IN_THE_PAST";
        return "GOOD";
}

static void
fill_drive (DeviceProperties *props, UDisksObject *drive_object, UDisksBlock *block)
{
        UDisksDrive *drive = drive_object != NULL ? udisks_object_peek_drive (drive_object) : NULL;
        UDisksDriveAta *ata = drive_object != NULL ? udisks_object_peek_drive_ata (drive_object) : NULL;
        const gchar *bus;
        const gchar *wwn;
        gint rotation_rate;

        props->drive_adapter = g_strdup ("/");
        props->drive_ports = empty_strv ();
        props->drive_similar_devices = empty_strv ();

        if (drive == NULL) {
                /* loop devices, RAID arrays, logical volumes... */
                props->device_is_media_available = TRUE;
                props->drive_vendor = g_strdup ("Linux");
                props->drive_revision = g_strdup ("");
                props->drive_serial = g_strdup ("");
                props->drive_wwn = g_strdup ("");
                props->drive_connection_interface = g_strdup ("virtual");
                props->drive_media_compatibility = empty_strv ();
                props->drive_media = g_strdup ("");
                props->drive_write_cache = g_strdup ("");
                props->drive_ata_smart_status = g_strdup ("");
                props->drive_ata_smart_selftest_status = g_strdup ("");
                props->drive_ata_smart_num_bad_sectors = -1;
                return;
        }

        props->device_detection_time = udisks_drive_get_time_detected (drive) / G_USEC_PER_SEC;
        props->device_media_detection_time = udisks_drive_get_time_media_detected (drive) / G_USEC_PER_SEC;
        props->device_is_removable = udisks_drive_get_media_removable (drive);
        props->device_is_media_available = udisks_drive_get_media_available (drive);
        props->device_is_media_change_detected = udisks_drive_get_media_change_detected (drive);
        props->device_is_media_change_detection_polling = props->device_is_media_change_detected;
        props->device_is_optical_disc = udisks_drive_get_optical (drive);

        props->drive_vendor = dup_str (udisks_drive_get_vendor (drive));
        props->drive_model = dup_str (udisks_drive_get_model (drive));
        props->drive_revision = dup_str (udisks_drive_get_revision (drive));
        props->drive_serial = dup_str (udisks_drive_get_serial (drive));
        /* without the 0x, which the application adds */
        wwn = udisks_drive_get_wwn (drive);
        if (wwn != NULL && g_str_has_prefix (wwn, "0x"))
                wwn += 2;
        props->drive_wwn = dup_str (wwn);

        bus = udisks_drive_get_connection_bus (drive);
        if (g_strcmp0 (bus, "ieee1394") == 0)
                bus = "firewire";
        else if (bus == NULL || *bus == '\0') {
                const gchar *file = udisks_block_get_device (block);

                if (ata != NULL)
                        bus = "ata";
                else if (g_str_has_prefix (file, "/dev/nvme"))
                        bus = "nvme";
                else if (g_str_has_prefix (file, "/dev/vd"))
                        bus = "virtio";
                else
                        bus = "scsi";
        }
        props->drive_connection_interface = g_strdup (bus);

        props->drive_media_compatibility = g_strdupv ((gchar **) udisks_drive_get_media_compatibility (drive));
        if (props->drive_media_compatibility == NULL)
                props->drive_media_compatibility = empty_strv ();
        props->drive_media = dup_str (udisks_drive_get_media (drive));
        props->drive_is_media_ejectable = udisks_drive_get_ejectable (drive);
        props->drive_can_detach = udisks_drive_get_can_power_off (drive);

        rotation_rate = udisks_drive_get_rotation_rate (drive); /* -1: rotates, at an unknown rate */
        props->drive_is_rotational = rotation_rate != 0;
        props->drive_rotation_rate = rotation_rate > 0 ? rotation_rate : 0;

        props->optical_disc_is_blank = udisks_drive_get_optical_blank (drive);
        props->optical_disc_num_tracks = udisks_drive_get_optical_num_tracks (drive);
        props->optical_disc_num_audio_tracks = udisks_drive_get_optical_num_audio_tracks (drive);
        props->optical_disc_num_sessions = udisks_drive_get_optical_num_sessions (drive);

        if (ata != NULL) {
                if (udisks_drive_ata_get_write_cache_supported (ata))
                        props->drive_write_cache = g_strdup (udisks_drive_ata_get_write_cache_enabled (ata) ?
                                                             "enabled" : "disabled");
                props->drive_can_spindown = udisks_drive_ata_get_pm_supported (ata);
                props->drive_ata_smart_is_available = udisks_drive_ata_get_smart_supported (ata) &&
                        udisks_drive_ata_get_smart_enabled (ata);
                props->drive_ata_smart_time_collected = udisks_drive_ata_get_smart_updated (ata);
                props->drive_ata_smart_status = g_strdup (get_smart_status (ata, udisks_block_get_size (block)));
                props->drive_ata_smart_is_failing = udisks_drive_ata_get_smart_failing (ata);
                props->drive_ata_smart_num_bad_sectors = udisks_drive_ata_get_smart_num_bad_sectors (ata);
                props->drive_ata_smart_power_on_seconds = udisks_drive_ata_get_smart_power_on_seconds (ata);
                props->drive_ata_smart_temperature = udisks_drive_ata_get_smart_temperature (ata);
                props->drive_ata_smart_selftest_status = dup_str (udisks_drive_ata_get_smart_selftest_status (ata));
        } else {
                props->drive_ata_smart_status = g_strdup ("");
                props->drive_ata_smart_selftest_status = g_strdup ("");
                props->drive_ata_smart_num_bad_sectors = -1;
        }
        if (props->drive_write_cache == NULL)
                props->drive_write_cache = g_strdup ("");
}

/* mdadm writes the name as "host:name" */
static void
split_md_name (const gchar *full, gchar **out_host, gchar **out_name)
{
        const gchar *colon = full != NULL ? strchr (full, ':') : NULL;

        *out_host = colon != NULL ? g_strndup (full, colon - full) : g_strdup ("");
        *out_name = dup_str (colon != NULL ? colon + 1 : full);
}

static void
fill_md (DeviceProperties *props, GduUdSnapshot *s, const gchar *path, UDisksBlock *block)
{
        UDisksObject *object;
        UDisksMDRaid *raid;

        /* a running array */
        object = lookup (s->path_to_object, udisks_block_get_mdraid (block));
        raid = object != NULL && !props->device_is_partition ? udisks_object_peek_mdraid (object) : NULL;
        if (raid != NULL) {
                const gchar *action = udisks_mdraid_get_sync_action (raid);
                GPtrArray *slaves = g_ptr_array_new ();
                GVariant *active = udisks_mdraid_get_active_devices (raid);

                props->device_is_linux_md = TRUE;
                props->linux_md_state = g_strdup (udisks_mdraid_get_running (raid) ? "active" : "inactive");
                props->linux_md_level = dup_str (udisks_mdraid_get_level (raid));
                props->linux_md_num_raid_devices = udisks_mdraid_get_num_devices (raid);
                props->linux_md_uuid = dup_str (udisks_mdraid_get_uuid (raid));
                split_md_name (udisks_mdraid_get_name (raid), &props->linux_md_home_host, &props->linux_md_name);
                props->linux_md_version = g_strdup ("");
                props->linux_md_is_degraded = udisks_mdraid_get_degraded (raid) > 0;
                /* empty for arrays without redundancy */
                if (action == NULL || *action == '\0' || strcmp (action, "frozen") == 0)
                        action = "idle";
                props->linux_md_sync_action = g_strdup (action);
                props->linux_md_sync_percentage = udisks_mdraid_get_sync_completed (raid) * 100.0;
                props->linux_md_sync_speed = udisks_mdraid_get_sync_rate (raid);

                if (active != NULL) {
                        GVariantIter iter;
                        const gchar *slave;

                        g_variant_iter_init (&iter, active);
                        while (g_variant_iter_next (&iter, "(&oi@as@t@a{sv})", &slave, NULL, NULL, NULL, NULL))
                                g_ptr_array_add (slaves, g_strdup (slave));
                }
                props->linux_md_slaves = ptr_array_to_strv (slaves, TRUE);

                g_free (props->drive_model);
                props->drive_model = g_strdup_printf ("Software RAID %s", props->linux_md_level);
                g_free (props->drive_serial);
                props->drive_serial = g_strdup (props->linux_md_uuid);
        }

        /* a component of one */
        object = lookup (s->path_to_object, udisks_block_get_mdraid_member (block));
        raid = object != NULL ? udisks_object_peek_mdraid (object) : NULL;
        if (raid != NULL) {
                GVariant *active = udisks_mdraid_get_active_devices (raid);

                props->device_is_linux_md_component = TRUE;
                props->linux_md_component_level = dup_str (udisks_mdraid_get_level (raid));
                props->linux_md_component_position = -1;
                props->linux_md_component_num_raid_devices = udisks_mdraid_get_num_devices (raid);
                props->linux_md_component_uuid = dup_str (udisks_mdraid_get_uuid (raid));
                split_md_name (udisks_mdraid_get_name (raid),
                               &props->linux_md_component_home_host,
                               &props->linux_md_component_name);
                props->linux_md_component_version = dup_str (udisks_block_get_id_version (block));

                if (active != NULL) {
                        GVariantIter iter;
                        const gchar *slave;
                        gint slot;
                        gchar **state;

                        g_variant_iter_init (&iter, active);
                        while (g_variant_iter_next (&iter, "(&oi^as@t@a{sv})", &slave, &slot, &state, NULL, NULL)) {
                                if (strcmp (slave, path) == 0 && props->linux_md_component_state == NULL) {
                                        props->linux_md_component_position = slot;
                                        props->linux_md_component_state = state;
                                        props->linux_md_component_holder =
                                                dup_path (lookup (s->mdraid_to_block,
                                                                               udisks_block_get_mdraid_member (block)));
                                } else {
                                        g_strfreev (state);
                                }
                        }
                }
        }

        if (props->linux_md_component_holder == NULL)
                props->linux_md_component_holder = g_strdup ("/");
        if (props->linux_md_component_state == NULL)
                props->linux_md_component_state = empty_strv ();
        if (props->linux_md_slaves == NULL)
                props->linux_md_slaves = empty_strv ();
}

static const struct {
        const gchar *operation;
        const gchar *id;
} job_ids[] = {
        { "filesystem-mount",         "FilesystemMount" },
        { "filesystem-unmount",       "FilesystemUnmount" },
        { "filesystem-modify",        "FilesystemSetLabel" },
        { "filesystem-check",         "FilesystemCheck" },
        { "filesystem-repair",        "FilesystemCheck" },
        { "format-mkfs",              "FilesystemCreate" },
        { "format-erase",             "FilesystemCreate" },
        { "encrypted-unlock",         "LuksUnlock" },
        { "encrypted-lock",           "LuksLock" },
        { "encrypted-modify",         "LuksChangePassphrase" },
        { "partition-create",         "PartitionCreate" },
        { "partition-delete",         "PartitionDelete" },
        { "partition-modify",         "PartitionModify" },
        { "md-raid-start",            "LinuxMdStart" },
        { "md-raid-stop",             "LinuxMdStop" },
        { "md-raid-create",           "LinuxMdCreate" },
        { "md-raid-add-device",       "LinuxMdAddSpare" },
        { "md-raid-remove-device",    "LinuxMdRemoveComponent" },
        { "md-raid-fault-device",     "LinuxMdRemoveComponent" },
        { "lvm-pv-create",            "LinuxLvm2VGAddPV" },
        { "lvm-vg-add-device",        "LinuxLvm2VGAddPV" },
        { "lvm-vg-empty-device",      "LinuxLvm2VGRemovePV" },
        { "lvm-vg-rem-device",        "LinuxLvm2VGRemovePV" },
        { "lvm-vg-rename",            "LinuxLvm2VGSetName" },
        { "lvm-vg-create-volume",     "LinuxLvm2LVCreate" },
        { "lvm-lvol-delete",          "LinuxLvm2LVRemove" },
        { "lvm-lvol-rename",          "LinuxLvm2LVSetName" },
        { "lvm-lvol-activate",        "LinuxLvm2LVStart" },
        { "lvm-lvol-deactivate",      "LinuxLvm2LVStop" },
        { "drive-eject",              "DriveEject" },
        /* udisks 2 doesn't say which one it is */
        { "ata-smart-selftest",       "DriveAtaSmartSelftest" },
};

static UDisksJob *
find_job (GduUdSnapshot *s, UDisksObject *object)
{
        UDisksBlock *block = udisks_object_peek_block (object);
        UDisksJob *job;

        job = lookup (s->path_to_job, g_dbus_object_get_object_path (G_DBUS_OBJECT (object)));
        /* what happens to a whole drive or array shows on its device, not on the partitions */
        if (job == NULL && block != NULL && udisks_object_peek_partition (object) == NULL) {
                if (is_set (udisks_block_get_drive (block)))
                        job = lookup (s->path_to_job, udisks_block_get_drive (block));
                if (job == NULL && is_set (udisks_block_get_mdraid (block)))
                        job = lookup (s->path_to_job, udisks_block_get_mdraid (block));
        }
        return job;
}

static void
fill_job (DeviceProperties *props, GduUdSnapshot *s, UDisksObject *object)
{
        UDisksJob *job = find_job (s, object);
        guint n;

        if (job == NULL) {
                props->job_id = g_strdup ("");
                return;
        }

        props->job_in_progress = TRUE;
        for (n = 0; n < G_N_ELEMENTS (job_ids); n++) {
                if (g_strcmp0 (udisks_job_get_operation (job), job_ids[n].operation) == 0)
                        props->job_id = g_strdup (job_ids[n].id);
        }
        if (props->job_id == NULL)
                props->job_id = dup_str (udisks_job_get_operation (job));
        props->job_initiated_by_uid = udisks_job_get_started_by_uid (job);
        props->job_is_cancellable = udisks_job_get_cancelable (job);
        props->job_percentage = udisks_job_get_progress_valid (job) ? udisks_job_get_progress (job) * 100.0 : -1.0;
}

/* ---------------------------------------------------------------------------------------------------- */
/* LVM is in a module of the daemon, which has its own library, so these use plain proxies */

static UDisksObject *get_object (GduUdProxy *proxy, const gchar *path);

static GDBusProxy *
get_lvm_iface (UDisksObject *object, const gchar *name)
{
        gchar *full_name = g_strconcat ("org.freedesktop.UDisks2.", name, NULL);
        GDBusInterface *iface = g_dbus_object_get_interface (G_DBUS_OBJECT (object), full_name);

        g_free (full_name);
        return iface != NULL ? G_DBUS_PROXY (iface) : NULL;
}

/* For strings and object paths; never NULL */
static gchar *
dup_lvm_string (GDBusProxy *proxy, const gchar *property)
{
        GVariant *value = proxy != NULL ? g_dbus_proxy_get_cached_property (proxy, property) : NULL;
        gchar *ret;

        ret = g_strdup (value != NULL && (g_variant_is_of_type (value, G_VARIANT_TYPE_STRING) ||
                                          g_variant_is_of_type (value, G_VARIANT_TYPE_OBJECT_PATH)) ?
                        g_variant_get_string (value, NULL) : "");
        g_clear_pointer (&value, g_variant_unref);
        return ret;
}

static guint64
get_lvm_uint64 (GDBusProxy *proxy, const gchar *property)
{
        GVariant *value = proxy != NULL ? g_dbus_proxy_get_cached_property (proxy, property) : NULL;
        guint64 ret;

        ret = value != NULL && g_variant_is_of_type (value, G_VARIANT_TYPE_UINT64) ? g_variant_get_uint64 (value) : 0;
        g_clear_pointer (&value, g_variant_unref);
        return ret;
}

static gboolean
get_lvm_boolean (GDBusProxy *proxy, const gchar *property)
{
        GVariant *value = proxy != NULL ? g_dbus_proxy_get_cached_property (proxy, property) : NULL;
        gboolean ret;

        ret = value != NULL && g_variant_is_of_type (value, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean (value);
        g_clear_pointer (&value, g_variant_unref);
        return ret;
}

/* The volumes of a group, to be freed with g_list_free_full(..., g_object_unref), in order of their
 * paths.  Pools for thin volumes have no device and can only be deleted along with their volumes, so
 * they are left out.
 */
static gint
compare_proxies (gconstpointer a, gconstpointer b)
{
        return strcmp (g_dbus_proxy_get_object_path ((GDBusProxy *) a),
                       g_dbus_proxy_get_object_path ((GDBusProxy *) b));
}

static GList *
get_group_members (GList *objects, const gchar *interface, const gchar *group_path)
{
        GList *l;
        GList *ret = NULL;

        for (l = objects; l != NULL; l = l->next) {
                GDBusProxy *member = get_lvm_iface (UDISKS_OBJECT (l->data), interface);
                gchar *path = dup_lvm_string (member, "VolumeGroup");

                if (member != NULL && g_strcmp0 (path, group_path) == 0)
                        ret = g_list_prepend (ret, g_object_ref (member));
                g_free (path);
                g_clear_object (&member);
        }
        return g_list_sort (ret, compare_proxies);
}

static gboolean
is_volume_pool (GDBusProxy *volume)
{
        gchar *type = dup_lvm_string (volume, "Type");
        gboolean ret = strcmp (type, "pool") == 0;

        g_free (type);
        return ret;
}

/* The daemon can leave the path of a deleted group in the property, so look for the group too */
static gboolean
is_in_no_group (GduUdProxy *proxy, const gchar *path, const gchar *unused)
{
        UDisksObject *object = get_object (proxy, path);
        GDBusProxy *device = object != NULL ? get_lvm_iface (object, "PhysicalVolume") : NULL;
        gchar *group_path = dup_lvm_string (device, "VolumeGroup");
        UDisksObject *group = get_object (proxy, group_path);
        gboolean ret = group == NULL;

        g_clear_object (&group);
        g_free (group_path);
        g_clear_object (&device);
        g_clear_object (&object);
        return ret;
}

static void
fill_lvm_group (DeviceProperties *props, GduUdSnapshot *s, const gchar *group_path, GDBusProxy *group)
{
        GPtrArray *volumes = g_ptr_array_new ();
        GPtrArray *devices = g_ptr_array_new ();
        GVariant *missing;
        GList *members;
        GList *l;

        props->linux_lvm2_pv_group_name = dup_lvm_string (group, "Name");
        props->linux_lvm2_pv_group_uuid = dup_lvm_string (group, "UUID");
        props->linux_lvm2_pv_group_size = get_lvm_uint64 (group, "Size");
        props->linux_lvm2_pv_group_unallocated_size = get_lvm_uint64 (group, "FreeSize");
        props->linux_lvm2_pv_group_extent_size = get_lvm_uint64 (group, "ExtentSize");

        members = get_group_members (s->objects, "LogicalVolume", group_path);
        for (l = members; l != NULL; l = l->next) {
                gchar *name = dup_lvm_string (l->data, "Name");
                gchar *uuid = dup_lvm_string (l->data, "UUID");

                if (!is_volume_pool (l->data) && *uuid != '\0')
                        g_ptr_array_add (volumes, g_strdup_printf ("name=%s;uuid=%s;size=%" G_GUINT64_FORMAT,
                                                                   name, uuid, get_lvm_uint64 (l->data, "Size")));
                g_free (uuid);
                g_free (name);
        }
        g_list_free_full (members, g_object_unref);

        members = get_group_members (s->objects, "PhysicalVolume", group_path);
        for (l = members; l != NULL; l = l->next) {
                UDisksObject *object = lookup (s->path_to_object, g_dbus_proxy_get_object_path (l->data));
                UDisksBlock *block = object != NULL ? udisks_object_peek_block (object) : NULL;
                guint64 size = get_lvm_uint64 (l->data, "Size");
                guint64 free_size = get_lvm_uint64 (l->data, "FreeSize");

                if (block != NULL && udisks_block_get_id_uuid (block) != NULL)
                        g_ptr_array_add (devices, g_strdup_printf ("uuid=%s;size=%" G_GUINT64_FORMAT
                                                                   ";allocated_size=%" G_GUINT64_FORMAT,
                                                                   udisks_block_get_id_uuid (block), size,
                                                                   size - MIN (free_size, size)));
        }
        g_list_free_full (members, g_object_unref);

        missing = g_dbus_proxy_get_cached_property (group, "MissingPhysicalVolumes");
        if (missing != NULL && g_variant_is_of_type (missing, G_VARIANT_TYPE_STRING_ARRAY)) {
                GVariantIter iter;
                const gchar *uuid;

                g_variant_iter_init (&iter, missing);
                while (g_variant_iter_next (&iter, "&s", &uuid))
                        g_ptr_array_add (devices, g_strdup_printf ("uuid=%s;size=0;allocated_size=0", uuid));
        }
        g_clear_pointer (&missing, g_variant_unref);

        props->linux_lvm2_pv_group_logical_volumes = ptr_array_to_strv (volumes, FALSE);
        props->linux_lvm2_pv_group_physical_volumes = ptr_array_to_strv (devices, FALSE);
}

static void
fill_lvm (DeviceProperties *props, GduUdSnapshot *s, UDisksObject *object, UDisksBlock *block)
{
        GDBusProxy *device = get_lvm_iface (object, "PhysicalVolume");
        GDBusProxy *lvm_block = get_lvm_iface (object, "Block.LVM2");
        GDBusProxy *volume = NULL;
        GDBusProxy *group = NULL;
        UDisksObject *other;
        gchar *path;

        path = dup_lvm_string (device, "VolumeGroup");
        other = lookup (s->path_to_object, path);
        group = other != NULL ? get_lvm_iface (other, "VolumeGroup") : NULL;
        if (group != NULL) {
                props->device_is_linux_lvm2_pv = TRUE;
                props->linux_lvm2_pv_uuid = dup_str (udisks_block_get_id_uuid (block));
                props->linux_lvm2_pv_num_metadata_areas = 1;
                fill_lvm_group (props, s, path, group);
        }
        g_clear_object (&group);
        g_free (path);

        path = dup_lvm_string (lvm_block, "LogicalVolume");
        other = lookup (s->path_to_object, path);
        volume = other != NULL ? get_lvm_iface (other, "LogicalVolume") : NULL;
        g_free (path);
        path = dup_lvm_string (volume, "VolumeGroup");
        other = lookup (s->path_to_object, path);
        group = other != NULL ? get_lvm_iface (other, "VolumeGroup") : NULL;
        if (group != NULL) {
                /* shown in its group */
                props->device_is_linux_lvm2_lv = TRUE;
                props->device_is_drive = FALSE;
                props->linux_lvm2_lv_name = dup_lvm_string (volume, "Name");
                props->linux_lvm2_lv_uuid = dup_lvm_string (volume, "UUID");
                props->linux_lvm2_lv_group_name = dup_lvm_string (group, "Name");
                props->linux_lvm2_lv_group_uuid = dup_lvm_string (group, "UUID");
        }
        g_clear_object (&group);
        g_clear_object (&volume);
        g_free (path);
        g_clear_object (&lvm_block);
        g_clear_object (&device);

        if (props->linux_lvm2_pv_group_logical_volumes == NULL)
                props->linux_lvm2_pv_group_logical_volumes = empty_strv ();
        if (props->linux_lvm2_pv_group_physical_volumes == NULL)
                props->linux_lvm2_pv_group_physical_volumes = empty_strv ();
}

/* The name in /sys/class/block, such as sda1, or etherd!e0.0 for /dev/etherd/e0.0 */
static gchar *
get_sysfs_name (UDisksBlock *block)
{
        gchar *file = udisks_block_dup_device (block);
        gchar *ret;

        if (file != NULL && g_str_has_prefix (file, "/dev/"))
                ret = g_strdelimit (g_strdup (file + strlen ("/dev/")), "/", '!');
        else
                ret = g_path_get_basename (file != NULL ? file : "");
        g_free (file);
        return ret;
}

DeviceProperties *
_gdu_ud_device_properties_new (GduUdSnapshot *s,
                               const gchar   *object_path)
{
        DeviceProperties *props;
        UDisksObject *object;
        UDisksObject *drive_object;
        UDisksBlock *block;
        UDisksFilesystem *filesystem;
        UDisksLoop *loop;
        gchar *basename;
        dev_t dev;

        object = lookup (s->path_to_object, object_path);
        block = object != NULL ? udisks_object_peek_block (object) : NULL;
        if (block == NULL)
                return NULL;

        props = g_new0 (DeviceProperties, 1);

        props->device_file = dup_str (udisks_block_get_device (block));
        props->device_file_presentation = dup_str (udisks_block_get_preferred_device (block));
        if (*props->device_file_presentation == '\0') {
                g_free (props->device_file_presentation);
                props->device_file_presentation = g_strdup (props->device_file);
        }
        basename = get_sysfs_name (block);
        props->native_path = g_strdup_printf ("/sys/class/block/%s", basename);
        g_free (basename);
        dev = udisks_block_get_device_number (block);
        props->device_major = major (dev);
        props->device_minor = minor (dev);
        fill_links (props, block);

        props->device_size = udisks_block_get_size (block);
        props->device_block_size = 512;
        props->device_is_read_only = udisks_block_get_read_only (block);
        props->device_is_system_internal = udisks_block_get_hint_system (block);
        props->device_presentation_hide = udisks_block_get_hint_ignore (block);
        props->device_presentation_nopolicy = !udisks_block_get_hint_auto (block);
        props->device_presentation_name = dup_str (udisks_block_get_hint_name (block));
        props->device_presentation_icon_name = dup_str (udisks_block_get_hint_icon_name (block));

        props->id_usage = dup_str (udisks_block_get_id_usage (block));
        props->id_type = dup_str (udisks_block_get_id_type (block));
        props->id_version = dup_str (udisks_block_get_id_version (block));
        props->id_uuid = dup_str (udisks_block_get_id_uuid (block));
        props->id_label = dup_str (udisks_block_get_id_label (block));

        filesystem = udisks_object_peek_filesystem (object);
        if (filesystem != NULL)
                props->device_mount_paths = g_strdupv ((gchar **) udisks_filesystem_get_mount_points (filesystem));
        if (props->device_mount_paths == NULL)
                props->device_mount_paths = empty_strv ();
        props->device_is_mounted = props->device_mount_paths[0] != NULL;

        fill_partition (props, s, object);
        fill_luks (props, s, object, block);

        drive_object = lookup (s->path_to_object, udisks_block_get_drive (block));
        fill_drive (props, drive_object, block);
        props->device_is_drive = !props->device_is_partition && !props->device_is_luks_cleartext;

        fill_md (props, s, object_path, block);
        fill_lvm (props, s, object, block);

        /* each path to a multipath drive; the drive itself is another device */
        if (strcmp (props->id_type, "mpath_member") == 0)
                props->device_is_linux_dmmp_component = TRUE;
        props->linux_dmmp_component_holder = g_strdup ("/");
        props->linux_dmmp_slaves = empty_strv ();

        loop = udisks_object_peek_loop (object);
        if (loop != NULL && !props->device_is_partition) {
                const gchar *file = udisks_loop_get_backing_file (loop);

                props->device_is_linux_loop = TRUE;
                props->linux_loop_filename = dup_str (file);
                if (props->drive_model == NULL) {
                        gchar *name = g_path_get_basename (props->linux_loop_filename);

                        props->drive_model = g_strdup_printf ("Loop: %s", name);
                        g_free (name);
                }
        }
        if (props->drive_model == NULL) {
                gchar *name = g_path_get_basename (props->device_file_presentation);

                /* a logical volume, zram... */
                props->drive_model = props->device_is_drive ? g_strdup (name) : g_strdup ("");
                g_free (name);
        }

        fill_job (props, s, object);

        return props;
}

/* ---------------------------------------------------------------------------------------------------- */
/* Proxies and operations */

/* Called from any thread */
static gchar *
get_identity (UDisksObject *object)
{
        UDisksBlock *block = udisks_object_get_block (object);
        UDisksPartition *partition = udisks_object_get_partition (object);
        gchar *drive = block != NULL ? udisks_block_dup_drive (block) : NULL;
        gchar *raid = block != NULL ? udisks_block_dup_mdraid (block) : NULL;
        gchar *backing = block != NULL ? udisks_block_dup_crypto_backing_device (block) : NULL;
        gchar *table = partition != NULL ? udisks_partition_dup_table (partition) : NULL;
        UDisksLoop *loop = udisks_object_get_loop (object);
        gchar *file = loop != NULL ? udisks_loop_dup_backing_file (loop) : NULL;
        gchar **symlinks = block != NULL ? udisks_block_dup_symlinks (block) : NULL;
        const gchar *mapping = "";
        gchar *ret;
        guint n;

        /* device-mapper numbers are used again as well */
        for (n = 0; symlinks != NULL && symlinks[n] != NULL; n++) {
                if (g_str_has_prefix (symlinks[n], "/dev/disk/by-id/dm-uuid-"))
                        mapping = symlinks[n];
        }

        ret = g_strdup_printf ("%s|%s|%s|%s|%s|%s|%" G_GUINT64_FORMAT,
                               drive != NULL ? drive : "",
                               raid != NULL ? raid : "",
                               backing != NULL ? backing : "",
                               file != NULL ? file : "",
                               mapping,
                               table != NULL ? table : "",
                               partition != NULL ? udisks_partition_get_offset (partition) : 0);
        g_strfreev (symlinks);
        g_free (file);
        g_clear_object (&loop);
        g_free (table);
        g_free (backing);
        g_free (raid);
        g_free (drive);
        g_clear_object (&partition);
        g_clear_object (&block);
        return ret;
}

gchar *
_gdu_ud_snapshot_get_identity (GduUdSnapshot *s,
                               const gchar   *object_path)
{
        UDisksObject *object = lookup (s->path_to_object, object_path);

        return object != NULL ? get_identity (object) : NULL;
}

struct _GduUdProxy
{
        volatile gint ref_count;

        GduPool *pool;          /* not a reference: the pool owns the proxies */
        UDisksClient *client;
        gchar *object_path;
        gchar *identity;        /* NULL for the daemon */
        volatile gint is_gone;  /* another device may have the path now, even one that looks the same */

        /* only used from the main thread */
        gboolean benchmark_running;
        gdouble benchmark_percentage;
        GCancellable *benchmark_cancellable;
};

GduUdProxy *
_gdu_ud_proxy_new (GduPool      *pool,
                   UDisksClient *client,
                   const gchar  *object_path,
                   const gchar  *identity)
{
        GduUdProxy *proxy;

        proxy = g_new0 (GduUdProxy, 1);
        proxy->ref_count = 1;
        proxy->pool = pool;
        proxy->client = g_object_ref (client);
        proxy->object_path = g_strdup (object_path);
        proxy->identity = g_strdup (identity);
        return proxy;
}

const gchar *
_gdu_ud_proxy_get_identity (GduUdProxy *proxy)
{
        return proxy->identity;
}

void
_gdu_ud_proxy_set_gone (GduUdProxy *proxy)
{
        g_atomic_int_set (&proxy->is_gone, 1);
}

gboolean
_gdu_ud_proxy_is_gone (GduUdProxy *proxy)
{
        return g_atomic_int_get (&proxy->is_gone);
}

static GduUdProxy *
proxy_ref (GduUdProxy *proxy)
{
        g_atomic_int_inc (&proxy->ref_count);
        return proxy;
}

void
_gdu_ud_proxy_free (GduUdProxy *proxy)
{
        if (!g_atomic_int_dec_and_test (&proxy->ref_count))
                return;
        g_object_unref (proxy->client);
        g_clear_object (&proxy->benchmark_cancellable);
        g_free (proxy->identity);
        g_free (proxy->object_path);
        g_free (proxy);
}

gboolean
_gdu_ud_proxy_get_local_job (GduUdProxy *proxy,
                             gdouble    *out_percentage)
{
        *out_percentage = proxy->benchmark_percentage;
        return proxy->benchmark_running;
}

typedef enum {
        REPLY_VOID,
        REPLY_STRING,
        REPLY_BOOLEAN,
        REPLY_UINT64,
        REPLY_PROCESSES,
        REPLY_BENCHMARK
} ReplyType;

typedef struct _Op Op;

/* Runs in a thread of its own, so it may block.  The main loop keeps running meanwhile and
 * updates what the udisks client knows.
 */
typedef gboolean (*OpFunc) (Op *op, GError **error);

struct _Op
{
        GduUdProxy *proxy;
        GduPool *pool;
        OpFunc func;

        /* what goes in; which is which depends on the operation */
        gchar *str[4];
        gchar **strv;
        gchar **fsoptions;
        guint64 num[2];
        gboolean flag;
        GPtrArray *others;      /* proxies of other devices that it changes */
        gboolean renumbers;     /* other partitions may get another number, and so another path */
        gboolean harmless;      /* may run while that happens */
        GCancellable *cancellable;

        /* what comes out */
        gchar *out_string;
        gboolean out_boolean;
        guint64 out_uint64;
        GPtrArray *out_array[3];

        ReplyType reply_type;
        GCallback callback;
        gpointer user_data;
};

/* These can be or contain passphrases */
static void
wipe_free (gchar *str)
{
        if (str != NULL)
                explicit_bzero (str, strlen (str));
        g_free (str);
}

static void
wipe_strfreev (gchar **strv)
{
        guint n;

        for (n = 0; strv != NULL && strv[n] != NULL; n++)
                wipe_free (strv[n]);
        g_free (strv);
}

/* This can run in either thread */
static void
op_free (Op *op)
{
        guint n;

        for (n = 0; n < G_N_ELEMENTS (op->str); n++)
                wipe_free (op->str[n]);
        wipe_strfreev (op->strv);
        wipe_strfreev (op->fsoptions);
        g_clear_object (&op->cancellable);
        g_free (op->out_string);
        for (n = 0; n < G_N_ELEMENTS (op->out_array); n++) {
                if (op->out_array[n] != NULL)
                        g_ptr_array_unref (op->out_array[n]);
        }
        /* op_done() has released the pool and the proxy, in the main thread */
        g_free (op);
}

static Op *
op_new (GduUdProxy *proxy,
        OpFunc      func,
        ReplyType   reply_type,
        GCallback   callback,
        gpointer    user_data)
{
        Op *op;

        op = g_new0 (Op, 1);
        op->proxy = proxy_ref (proxy);
        op->pool = g_object_ref (proxy->pool);
        op->func = func;
        op->reply_type = reply_type;
        op->callback = callback;
        op->user_data = user_data;
        return op;
}

/* For devices that are given by their path only */
static void
op_add_device (Op *op, const gchar *object_path)
{
        GduDevice *device = gdu_pool_get_by_object_path (op->pool, object_path);

        if (op->others == NULL)
                op->others = g_ptr_array_new_with_free_func ((GDestroyNotify) _gdu_ud_proxy_free);
        if (device != NULL) {
                g_ptr_array_add (op->others, proxy_ref (_gdu_device_get_proxy (device)));
                g_object_unref (device);
        } else {
                GduUdProxy *proxy = _gdu_ud_proxy_new (op->pool, op->proxy->client, object_path, "");

                _gdu_ud_proxy_set_gone (proxy);
                g_ptr_array_add (op->others, proxy);
        }
}

static GRWLock renumber_lock;

static gboolean check_identity (GduUdProxy *proxy, GError **error);

static void
op_thread (GTask        *task,
           gpointer      source_object,
           gpointer      task_data,
           GCancellable *cancellable)
{
        Op *op = task_data;
        GError *error = NULL;
        gboolean locked;
        gboolean ret;
        guint n;

        /* The daemon finds devices by their path only, so nothing else may be going on, not even a
         * question for a password, while partitions are renumbered.
         */
        locked = TRUE;
        if (op->harmless)
                locked = FALSE;
        else if (op->renumbers ? !g_rw_lock_writer_trylock (&renumber_lock) : !g_rw_lock_reader_trylock (&renumber_lock)) {
                g_task_return_new_error (task, GDU_ERROR, GDU_ERROR_BUSY,
                                         _("Another operation is still running. Try again when it is done."));
                return;
        }

        ret = check_identity (op->proxy, &error);
        for (n = 0; ret && op->others != NULL && n < op->others->len; n++)
                ret = check_identity (op->others->pdata[n], &error);
        ret = ret && op->func (op, &error);

        if (locked && op->renumbers)
                g_rw_lock_writer_unlock (&renumber_lock);
        else if (locked)
                g_rw_lock_reader_unlock (&renumber_lock);

        if (ret)
                g_task_return_boolean (task, TRUE);
        else if (error != NULL)
                g_task_return_error (task, error);
        else
                g_task_return_new_error (task, GDU_ERROR, GDU_ERROR_FAILED, _("Unknown error"));
}

static void
op_done (GObject      *source_object,
         GAsyncResult *result,
         gpointer      user_data)
{
        Op *op = g_task_get_task_data (G_TASK (result));
        GError *error = NULL;

        g_task_propagate_boolean (G_TASK (result), &error);

        if (op->reply_type == REPLY_BENCHMARK) {
                op->proxy->benchmark_running = FALSE;
                g_clear_object (&op->proxy->benchmark_cancellable);
        }

        /* The callbacks look at the devices, so these must show what the operation did */
        _gdu_pool_resync (op->pool);

        switch (op->reply_type) {
        case REPLY_VOID:
                ((GduUdReply) op->callback) (op->proxy, error, op->user_data);
                break;
        case REPLY_STRING:
                ((GduUdStringReply) op->callback) (op->proxy,
                                                   error == NULL ? g_steal_pointer (&op->out_string) : NULL,
                                                   error, op->user_data);
                break;
        case REPLY_BOOLEAN:
                ((GduUdBooleanReply) op->callback) (op->proxy, op->out_boolean, error, op->user_data);
                break;
        case REPLY_UINT64:
                ((GduUdUint64Reply) op->callback) (op->proxy, op->out_uint64, error, op->user_data);
                break;
        case REPLY_PROCESSES:
                ((GduUdProcessesReply) op->callback) (op->proxy, op->out_array[0], error, op->user_data);
                break;
        case REPLY_BENCHMARK:
                /* on success the callback releases them */
                ((GduUdBenchmarkReply) op->callback) (op->proxy,
                                                      error == NULL ? g_steal_pointer (&op->out_array[0]) : NULL,
                                                      error == NULL ? g_steal_pointer (&op->out_array[1]) : NULL,
                                                      error == NULL ? g_steal_pointer (&op->out_array[2]) : NULL,
                                                      error, op->user_data);
                break;
        }

        g_clear_pointer (&op->others, g_ptr_array_unref);
        g_clear_pointer (&op->proxy, _gdu_ud_proxy_free);
        g_clear_object (&op->pool);
}

static void
op_start (Op *op)
{
        GTask *task;

        task = g_task_new (NULL, NULL, op_done, NULL);
        g_task_set_task_data (task, op, (GDestroyNotify) op_free);
        g_task_run_in_thread (task, op_thread);
        g_object_unref (task);
}

/* ---------------------------------------------------------------------------------------------------- */
/* Helpers for the threads */

/* Newly-made objects and changes arrive in the main thread, some time after the call has returned */
#define WAIT_STEP_USEC (50 * 1000)
#define WAIT_MAX_USEC  (10 * G_USEC_PER_SEC)

typedef gchar *(*WaitFunc) (GduUdProxy *proxy, const gchar *path);

static gchar *
wait_for (GduUdProxy *proxy, WaitFunc func, const gchar *path)
{
        gchar *ret;
        gint64 deadline;

        deadline = g_get_monotonic_time () + WAIT_MAX_USEC;
        while ((ret = func (proxy, path)) == NULL && g_get_monotonic_time () < deadline)
                g_usleep (WAIT_STEP_USEC);
        return ret;
}

static UDisksObject *
get_object (GduUdProxy *proxy, const gchar *path)
{
        GDBusObject *object = NULL;

        if (is_set (path))
                object = g_dbus_object_manager_get_object (udisks_client_get_object_manager (proxy->client), path);
        return object != NULL ? UDISKS_OBJECT (object) : NULL;
}

/* Whether the device is still the one that the user was shown */
static gboolean
check_identity (GduUdProxy *proxy, GError **error)
{
        UDisksObject *object;
        gchar *identity;
        gboolean ret;

        if (proxy->identity == NULL)
                return TRUE;

        object = get_object (proxy, proxy->object_path);
        identity = object != NULL ? get_identity (object) : NULL;
        ret = !_gdu_ud_proxy_is_gone (proxy) && g_strcmp0 (identity, proxy->identity) == 0;
        if (!ret)
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, _("The device is no longer there"));
        g_free (identity);
        g_clear_object (&object);
        return ret;
}

/* Like wait_for(), for changes without which the operation has not worked */
static gboolean
wait_or_fail (GduUdProxy *proxy, WaitFunc func, const gchar *path, GError **error)
{
        gchar *result = wait_for (proxy, func, path);

        if (result == NULL)
                g_set_error (error, GDU_ERROR, GDU_ERROR_BUSY,
                             _("The device is still in use after the operation"));
        g_free (result);
        return result != NULL;
}

static gchar *
wait_block_exists (GduUdProxy *proxy, const gchar *path)
{
        UDisksObject *object = get_object (proxy, path);
        gchar *ret = NULL;

        if (object != NULL && udisks_object_peek_block (object) != NULL)
                ret = g_strdup (path);
        g_clear_object (&object);
        return ret;
}

static gchar *
wait_cleartext (GduUdProxy *proxy, const gchar *path)
{
        UDisksObject *object = get_object (proxy, path);
        UDisksEncrypted *encrypted;
        gchar *cleartext = NULL;
        gchar *ret = NULL;

        encrypted = object != NULL ? udisks_object_get_encrypted (object) : NULL;
        if (encrypted != NULL)
                cleartext = udisks_encrypted_dup_cleartext_device (encrypted);
        if (is_set (cleartext))
                ret = wait_block_exists (proxy, cleartext);
        g_free (cleartext);
        g_clear_object (&encrypted);
        g_clear_object (&object);
        return ret;
}

static gchar *
wait_locked (GduUdProxy *proxy, const gchar *path)
{
        gchar *cleartext = wait_cleartext (proxy, path);

        if (cleartext == NULL)
                return g_strdup (path);
        g_free (cleartext);
        return NULL;
}

/* The block device of a RAID array */
static gchar *
wait_array_block (GduUdProxy *proxy, const gchar *path)
{
        GList *objects;
        GList *l;
        gchar *ret = NULL;

        objects = g_dbus_object_manager_get_objects (udisks_client_get_object_manager (proxy->client));
        for (l = objects; l != NULL && ret == NULL; l = l->next) {
                UDisksBlock *block = udisks_object_get_block (UDISKS_OBJECT (l->data));
                UDisksPartition *partition = udisks_object_get_partition (UDISKS_OBJECT (l->data));

                if (block != NULL && partition == NULL) {
                        gchar *raid = udisks_block_dup_mdraid (block);

                        if (g_strcmp0 (raid, path) == 0)
                                ret = g_strdup (g_dbus_object_get_object_path (G_DBUS_OBJECT (l->data)));
                        g_free (raid);
                }
                g_clear_object (&block);
                g_clear_object (&partition);
        }
        g_list_free_full (objects, g_object_unref);
        return ret;
}

static gchar *
wait_array_stopped (GduUdProxy *proxy, const gchar *path)
{
        gchar *block = wait_array_block (proxy, path);

        if (block == NULL)
                return g_strdup (path);
        g_free (block);
        return NULL;
}

static gboolean
is_mounted (GduUdProxy *proxy, const gchar *path)
{
        UDisksObject *object = get_object (proxy, path);
        UDisksFilesystem *filesystem;
        gchar **mount_points = NULL;
        gboolean ret;

        filesystem = object != NULL ? udisks_object_get_filesystem (object) : NULL;
        if (filesystem != NULL)
                mount_points = udisks_filesystem_dup_mount_points (filesystem);
        ret = mount_points != NULL && mount_points[0] != NULL;
        g_strfreev (mount_points);
        g_clear_object (&filesystem);
        g_clear_object (&object);
        return ret;
}

static gchar *
wait_mounted (GduUdProxy *proxy, const gchar *path)
{
        return is_mounted (proxy, path) ? g_strdup (path) : NULL;
}

static gchar *
wait_unmounted (GduUdProxy *proxy, const gchar *path)
{
        return is_mounted (proxy, path) ? NULL : g_strdup (path);
}

/* Gets an interface of an object, ready for calls that can take hours. Sets @error if it isn't there. */
static gpointer
get_iface (GduUdProxy *proxy, const gchar *path, const gchar *name, GError **error)
{
        UDisksObject *object = get_object (proxy, path);
        GDBusInterface *iface = NULL;

        if (object != NULL) {
                gchar *full_name = g_strconcat ("org.freedesktop.UDisks2.", name, NULL);

                iface = g_dbus_object_get_interface (G_DBUS_OBJECT (object), full_name);
                g_free (full_name);
        }
        if (iface != NULL) {
                g_dbus_proxy_set_default_timeout (G_DBUS_PROXY (iface), G_MAXINT);
        } else if (object == NULL) {
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, _("The device is no longer there"));
        } else {
                g_set_error (error, GDU_ERROR, GDU_ERROR_NOT_SUPPORTED,
                             _("The device does not support this operation"));
        }
        g_clear_object (&object);
        return iface;
}

/* As above, for the drive that the device belongs to */
static gpointer
get_drive_iface (GduUdProxy *proxy, const gchar *name, GError **error)
{
        UDisksBlock *block;
        gchar *path;
        gpointer iface;

        block = get_iface (proxy, proxy->object_path, "Block", error);
        if (block == NULL)
                return NULL;
        path = udisks_block_dup_drive (block);
        g_object_unref (block);
        if (is_set (path)) {
                iface = get_iface (proxy, path, name, error);
        } else {
                iface = NULL;
                g_set_error (error, GDU_ERROR, GDU_ERROR_NOT_SUPPORTED,
                             _("The device does not support this operation"));
        }
        g_free (path);
        return iface;
}

/* As above, for the array that the device is */
static gpointer
get_array_iface (GduUdProxy *proxy, gchar **out_path, GError **error)
{
        UDisksBlock *block;
        gpointer iface;

        block = get_iface (proxy, proxy->object_path, "Block", error);
        if (block == NULL)
                return NULL;
        *out_path = udisks_block_dup_mdraid (block);
        g_object_unref (block);
        iface = is_set (*out_path) ? get_iface (proxy, *out_path, "MDRaid", error) : NULL;
        if (iface == NULL && error != NULL && *error == NULL)
                g_set_error (error, GDU_ERROR, GDU_ERROR_NOT_SUPPORTED, _("The device is not a RAID array"));
        return iface;
}

static GVariant *
no_options (void)
{
        return g_variant_new ("a{sv}", NULL);
}

static const gchar *
get_option (gchar **options, const gchar *key)
{
        guint n;
        gsize len = strlen (key);

        for (n = 0; options != NULL && options[n] != NULL; n++) {
                if (strncmp (options[n], key, len) == 0 && options[n][len] == '=')
                        return options[n] + len + 1;
        }
        return NULL;
}

/* If udev has failed to read the partition, the type is missing.  Better assume the worst then. */
static gboolean
is_logical (UDisksPartition *partition)
{
        gchar *type = udisks_partition_dup_type_ (partition);
        gboolean ret = (!is_set (type) || g_str_has_prefix (type, "0x")) &&
                       udisks_partition_get_number (partition) >= 5;

        g_free (type);
        return ret;
}

static gboolean
read_sysfs_number (const gchar *device_name, const gchar *attribute, guint64 *value)
{
        gchar *file = g_build_filename ("/sys/class/block", device_name, attribute, NULL);
        gchar *contents = NULL;
        gboolean ret = g_file_get_contents (file, &contents, NULL, NULL);

        if (ret)
                *value = g_ascii_strtoull (contents, NULL, 10);
        g_free (contents);
        g_free (file);
        return ret;
}

/* Whether the kernel has the partition under the number that it has in the table.  The daemon takes the
 * number from the name of the device when it changes the table, so it would change another one if not.
 */
static gboolean
is_in_step (GduUdProxy *proxy, UDisksPartition *partition)
{
        UDisksBlock *block = get_iface (proxy, g_dbus_proxy_get_object_path (G_DBUS_PROXY (partition)), "Block", NULL);
        gchar *name = block != NULL ? get_sysfs_name (block) : g_strdup ("");
        guint64 number = 0;
        guint64 start = 0;
        gboolean ret;

        if (g_str_has_prefix (name, "dm-"))
                ret = TRUE;     /* made by kpartx, the kernel doesn't know */
        else
                ret = read_sysfs_number (name, "partition", &number) &&
                      read_sysfs_number (name, "start", &start) &&
                      number == udisks_partition_get_number (partition) &&
                      start * 512 == udisks_partition_get_offset (partition);
        g_free (name);
        g_clear_object (&block);
        return ret;
}

static gchar *
wait_in_step (GduUdProxy *proxy, const gchar *path)
{
        UDisksPartition *partition = get_iface (proxy, path, "Partition", NULL);
        gboolean ret = partition != NULL && is_in_step (proxy, partition);

        g_clear_object (&partition);
        return ret ? g_strdup (path) : NULL;
}

static gboolean
set_out_of_step (GError **error)
{
        g_set_error_literal (error, GDU_ERROR, GDU_ERROR_BUSY,
                             _("The system does not use the current partition table of the disk. "
                               "Restart the computer before you change its partitions."));
        return FALSE;
}

/* The last change may only just have been made, so give the system some time */
static gboolean
check_in_step (GduUdProxy *proxy, GError **error)
{
        gchar *result = wait_for (proxy, wait_in_step, proxy->object_path);

        g_free (result);
        return result != NULL || set_out_of_step (error);
}

/* Whether a partition's type only tells what kind of data is on it, so that it should follow the file
 * system.  Others have a meaning of their own, such as that of the EFI system partition.
 */
static gboolean
has_generic_type (GduUdProxy *proxy, const gchar *path)
{
        static const gchar *generic_types[] = {
                "0fc63daf-8483-4772-8e79-3d69d8477de4", /* Linux file system */
                "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7", /* Microsoft basic data */
                "0657fd6d-a4ab-43c4-84e5-0933c84b4f4f", /* Linux swap */
                "0x01", "0x04", "0x06", "0x07", "0x0b", "0x0c", "0x0e", "0x82", "0x83",
                NULL
        };
        UDisksPartition *partition = get_iface (proxy, path, "Partition", NULL);
        gchar *type = NULL;
        gboolean ret = FALSE;
        guint n;

        if (partition != NULL)
                type = udisks_partition_dup_type_ (partition);
        /* leave the type alone if that could change another partition */
        for (n = 0; type != NULL && is_in_step (proxy, partition) && generic_types[n] != NULL; n++) {
                if (g_ascii_strcasecmp (type, generic_types[n]) == 0)
                        ret = TRUE;
        }
        g_free (type);
        g_clear_object (&partition);
        return ret;
}

/* Puts a file system on @path */
static gboolean
format (GduUdProxy *proxy, const gchar *path, const gchar *fstype, gchar **fsoptions,
        gboolean update_type, GError **error)
{
        UDisksBlock *block;
        GVariantBuilder options;
        const gchar *value;
        gboolean ret;

        block = get_iface (proxy, path, "Block", error);
        if (block == NULL)
                return FALSE;

        g_variant_builder_init (&options, G_VARIANT_TYPE_VARDICT);
        value = get_option (fsoptions, "label");
        if (value != NULL)
                g_variant_builder_add (&options, "{sv}", "label", g_variant_new_string (value));
        value = get_option (fsoptions, "luks_encrypt");
        if (value != NULL)
                g_variant_builder_add (&options, "{sv}", "encrypt.passphrase", g_variant_new_string (value));
        if (get_option (fsoptions, "take_ownership_uid") != NULL)
                g_variant_builder_add (&options, "{sv}", "take-ownership", g_variant_new_boolean (TRUE));
        if (update_type)
                g_variant_builder_add (&options, "{sv}", "update-partition-type", g_variant_new_boolean (TRUE));

        ret = udisks_block_call_format_sync (block, fstype, g_variant_builder_end (&options), NULL, error);
        g_object_unref (block);
        return ret;
}

/* ---------------------------------------------------------------------------------------------------- */
/* File systems */

static GList *get_partitions (GduUdProxy *proxy, const gchar *table_path);

/* While no volume of a volume group is active, nothing but this keeps its disks from being erased */
static gboolean
check_in_no_group (GduUdProxy *proxy, const gchar *path, GError **error)
{
        GList *partitions = get_partitions (proxy, path);
        GList *l;
        gboolean ret = is_in_no_group (proxy, path, NULL);

        for (l = partitions; ret && l != NULL; l = l->next)
                ret = is_in_no_group (proxy, g_dbus_proxy_get_object_path (l->data), NULL);
        g_list_free_full (partitions, g_object_unref);
        if (!ret)
                g_set_error_literal (error, GDU_ERROR, GDU_ERROR_BUSY,
                                     _("It is a physical volume of a volume group, or has one. Remove it from the "
                                       "volume group first."));
        return ret;
}

static gboolean
filesystem_create (Op *op, GError **error)
{
        return check_in_no_group (op->proxy, op->proxy->object_path, error) &&
               format (op->proxy, op->proxy->object_path, op->str[0], op->strv,
                       has_generic_type (op->proxy, op->proxy->object_path), error);
}

void
_gdu_ud_device_filesystem_create_async (GduUdProxy *proxy, const char *fstype, const char **options,
                                        GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, filesystem_create, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (fstype);
        op->strv = g_strdupv ((gchar **) options);
        op_start (op);
}

static gboolean
filesystem_mount (Op *op, GError **error)
{
        UDisksFilesystem *filesystem;
        GVariantBuilder options;
        gboolean ret;

        filesystem = get_iface (op->proxy, op->proxy->object_path, "Filesystem", error);
        if (filesystem == NULL)
                return FALSE;

        g_variant_builder_init (&options, G_VARIANT_TYPE_VARDICT);
        if (op->str[0] != NULL && *op->str[0] != '\0')
                g_variant_builder_add (&options, "{sv}", "fstype", g_variant_new_string (op->str[0]));
        if (op->strv != NULL && op->strv[0] != NULL)
                g_variant_builder_add (&options, "{sv}", "options",
                                       g_variant_new_take_string (g_strjoinv (",", op->strv)));

        ret = udisks_filesystem_call_mount_sync (filesystem, g_variant_builder_end (&options),
                                                 &op->out_string, NULL, error);
        g_object_unref (filesystem);
        if (ret)
                g_free (wait_for (op->proxy, wait_mounted, op->proxy->object_path));
        return ret;
}

void
_gdu_ud_device_filesystem_mount_async (GduUdProxy *proxy, const char *fstype, const char **options,
                                       GduUdStringReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, filesystem_mount, REPLY_STRING, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (fstype);
        op->strv = g_strdupv ((gchar **) options);
        op_start (op);
}

static gboolean
filesystem_unmount (Op *op, GError **error)
{
        UDisksFilesystem *filesystem;
        gchar **mount_points;
        guint count;
        guint n;
        gboolean ret = TRUE;

        filesystem = get_iface (op->proxy, op->proxy->object_path, "Filesystem", error);
        if (filesystem == NULL)
                return FALSE;

        /* a call unmounts one of them; the device is only free once all are gone */
        mount_points = udisks_filesystem_dup_mount_points (filesystem);
        count = mount_points != NULL ? g_strv_length (mount_points) : 0;
        g_strfreev (mount_points);
        for (n = 0; ret && n < MAX (count, 1); n++) {
                GError *local_error = NULL;

                ret = udisks_filesystem_call_unmount_sync (filesystem, no_options (), NULL, &local_error);
                if (!ret && n > 0 && g_error_matches (local_error, UDISKS_ERROR, UDISKS_ERROR_NOT_MOUNTED)) {
                        /* the kernel has unmounted a copy along with an earlier one */
                        g_clear_error (&local_error);
                        ret = TRUE;
                        break;
                }
                if (!ret)
                        g_propagate_error (error, local_error);
        }
        g_object_unref (filesystem);
        if (ret)
                ret = wait_or_fail (op->proxy, wait_unmounted, op->proxy->object_path, error);
        return ret;
}

void
_gdu_ud_device_filesystem_unmount_async (GduUdProxy *proxy, const char **options,
                                         GduUdReply callback, gpointer user_data)
{
        op_start (op_new (proxy, filesystem_unmount, REPLY_VOID, G_CALLBACK (callback), user_data));
}

static gboolean
filesystem_check (Op *op, GError **error)
{
        UDisksFilesystem *filesystem;
        gboolean ret;

        filesystem = get_iface (op->proxy, op->proxy->object_path, "Filesystem", error);
        if (filesystem == NULL)
                return FALSE;

        /* udisks 1 repaired what it found in the same call, and the button says so */
        ret = udisks_filesystem_call_check_sync (filesystem, no_options (), &op->out_boolean, NULL, error);
        if (ret && !op->out_boolean)
                ret = udisks_filesystem_call_repair_sync (filesystem, no_options (), &op->out_boolean, NULL, error);
        g_object_unref (filesystem);
        return ret;
}

void
_gdu_ud_device_filesystem_check_async (GduUdProxy *proxy, const char **options,
                                       GduUdBooleanReply callback, gpointer user_data)
{
        op_start (op_new (proxy, filesystem_check, REPLY_BOOLEAN, G_CALLBACK (callback), user_data));
}

static gboolean
filesystem_set_label (Op *op, GError **error)
{
        UDisksFilesystem *filesystem;
        gboolean ret;

        filesystem = get_iface (op->proxy, op->proxy->object_path, "Filesystem", error);
        if (filesystem == NULL)
                return FALSE;
        ret = udisks_filesystem_call_set_label_sync (filesystem, op->str[0], no_options (), NULL, error);
        g_object_unref (filesystem);
        return ret;
}

void
_gdu_ud_device_filesystem_set_label_async (GduUdProxy *proxy, const char *new_label,
                                           GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, filesystem_set_label, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = dup_str (new_label);
        op_start (op);
}

/* ---------------------------------------------------------------------------------------------------- */
/* Open files. udisks 2 can't list them, so this only sees processes that the user may look at. */

static void
process_free (gpointer data)
{
        GduUdProcess *process = data;

        g_free (process->command_line);
        g_free (process);
}

/* Only reads where the link points to.  Looking at the file itself could hang, e.g. on a network that
 * is gone.
 */
static gboolean
is_below (const gchar *dir, const gchar *name, const gchar *mount_point)
{
        gchar *path = g_build_filename (dir, name, NULL);
        gchar *target = g_file_read_link (path, NULL);
        gsize len = strlen (mount_point);
        gboolean ret;

        ret = target != NULL && strncmp (target, mount_point, len) == 0 &&
              (target[len] == '\0' || target[len] == '/' || g_str_equal (mount_point, "/"));
        g_free (target);
        g_free (path);
        return ret;
}

static gboolean
process_uses_device (const gchar *proc_dir, const gchar *mount_point)
{
        gchar *fd_dir;
        GDir *dir;
        const gchar *name;
        gboolean ret;

        if (is_below (proc_dir, "cwd", mount_point) ||
            (!g_str_equal (mount_point, "/") && is_below (proc_dir, "root", mount_point)) ||
            is_below (proc_dir, "exe", mount_point))
                return TRUE;

        ret = FALSE;
        fd_dir = g_build_filename (proc_dir, "fd", NULL);
        dir = g_dir_open (fd_dir, 0, NULL);
        while (dir != NULL && !ret && (name = g_dir_read_name (dir)) != NULL)
                ret = is_below (fd_dir, name, mount_point);
        if (dir != NULL)
                g_dir_close (dir);
        g_free (fd_dir);
        return ret;
}

gboolean
_gdu_ud_device_filesystem_list_open_files (GduUdProxy *proxy, GPtrArray **processes, GError **error)
{
        UDisksFilesystem *filesystem;
        gchar **mount_points;
        const gchar *name;
        GDir *dir;

        filesystem = get_iface (proxy, proxy->object_path, "Filesystem", error);
        if (filesystem == NULL)
                return FALSE;
        mount_points = udisks_filesystem_dup_mount_points (filesystem);
        g_object_unref (filesystem);

        *processes = g_ptr_array_new_with_free_func (process_free);
        if (mount_points == NULL || mount_points[0] == NULL)
                goto out;

        dir = g_dir_open ("/proc", 0, NULL);
        while (dir != NULL && (name = g_dir_read_name (dir)) != NULL) {
                gchar *proc_dir;
                struct stat proc_buf;

                if (!g_ascii_isdigit (name[0]))
                        continue;
                proc_dir = g_build_filename ("/proc", name, NULL);
                if (stat (proc_dir, &proc_buf) == 0 && process_uses_device (proc_dir, mount_points[0])) {
                        GduUdProcess *process = g_new0 (GduUdProcess, 1);
                        gchar *cmdline_file = g_build_filename (proc_dir, "cmdline", NULL);
                        gsize len = 0;
                        gsize n;

                        process->pid = atoi (name);
                        process->uid = proc_buf.st_uid;
                        if (g_file_get_contents (cmdline_file, &process->command_line, &len, NULL)) {
                                /* the arguments are separated by NUL */
                                for (n = 0; n + 1 < len; n++) {
                                        if (process->command_line[n] == '\0')
                                                process->command_line[n] = ' ';
                                }
                        }
                        if (process->command_line == NULL)
                                process->command_line = g_strdup ("");
                        g_ptr_array_add (*processes, process);
                        g_free (cmdline_file);
                }
                g_free (proc_dir);
        }
        if (dir != NULL)
                g_dir_close (dir);
 out:
        g_strfreev (mount_points);
        return TRUE;
}

static gboolean
filesystem_list_open_files (Op *op, GError **error)
{
        return _gdu_ud_device_filesystem_list_open_files (op->proxy, &op->out_array[0], error);
}

void
_gdu_ud_device_filesystem_list_open_files_async (GduUdProxy *proxy,
                                                 GduUdProcessesReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, filesystem_list_open_files, REPLY_PROCESSES, G_CALLBACK (callback), user_data);

        op->harmless = TRUE;
        op_start (op);
}

/* ---------------------------------------------------------------------------------------------------- */
/* Partitions */

static guint64
flags_to_number (const gchar *scheme, gchar **flags, guint64 old)
{
        guint64 bit;
        const gchar *name;
        guint n;

        if (g_strcmp0 (scheme, "dos") == 0) {
                name = "boot";
                bit = 0x80;
        } else if (g_strcmp0 (scheme, "gpt") == 0) {
                name = "required";
                bit = 1;
        } else {
                return old;
        }

        /* keep the ones that the application doesn't know about */
        old &= ~bit;
        for (n = 0; flags != NULL && flags[n] != NULL; n++) {
                if (strcmp (flags[n], name) == 0)
                        old |= bit;
        }
        return old;
}

static gchar *
get_table_type (GduUdProxy *proxy, const gchar *table_path, GError **error)
{
        UDisksPartitionTable *table;
        gchar *ret;

        table = get_iface (proxy, table_path, "PartitionTable", error);
        if (table == NULL)
                return NULL;
        ret = udisks_partition_table_dup_type_ (table);
        g_object_unref (table);
        return ret != NULL ? ret : g_strdup ("");
}

/* The partitions of a table, to be freed with g_list_free_full(..., g_object_unref) */
static GList *
get_partitions (GduUdProxy *proxy, const gchar *table_path)
{
        GList *objects;
        GList *l;
        GList *ret = NULL;

        objects = g_dbus_object_manager_get_objects (udisks_client_get_object_manager (proxy->client));
        for (l = objects; l != NULL; l = l->next) {
                UDisksPartition *partition = udisks_object_get_partition (UDISKS_OBJECT (l->data));
                gchar *path = partition != NULL ? udisks_partition_dup_table (partition) : NULL;

                if (g_strcmp0 (path, table_path) == 0)
                        ret = g_list_prepend (ret, g_object_ref (partition));
                g_free (path);
                g_clear_object (&partition);
        }
        g_list_free_full (objects, g_object_unref);
        return ret;
}

static gboolean
is_extended_type (const gchar *type)
{
        gint number = type != NULL && g_str_has_prefix (type, "0x") ? strtol (type, NULL, 0) : 0;

        return number == 0x05 || number == 0x0f || number == 0x85;
}

static gboolean
is_extended (UDisksPartition *partition)
{
        gchar *type = udisks_partition_dup_type_ (partition);
        gboolean ret = is_extended_type (type);

        g_free (type);
        return ret;
}

#define MIB                 G_GUINT64_CONSTANT (1048576)
#define ALIGN_UP(value)     (((value) + grain - 1) / grain * grain)

/* The daemon starts partitions at multiples of this, as libfdisk does */
static guint64
get_grain (const gchar *device_name)
{
        guint64 optimal = 0;

        /* some USB adapters claim odd sizes */
        if (read_sysfs_number (device_name, "queue/optimal_io_size", &optimal) &&
            optimal > MIB && optimal % 4096 == 0)
                return optimal;
        return MIB;
}

/* The application offers all the space between two partitions.  In a DOS table a part of it can't be
 * used: the first MiB of the disk, and in an extended partition the MiB before each logical one, where
 * that one is described.  udisks 1 shrank the partition to fit, udisks 2 refuses.
 *
 * @out_logical is set if it is to be a logical partition.
 */
static gboolean
fit_into_dos_table (GduUdProxy *proxy, gboolean extended, guint64 *offset, guint64 *size,
                    gboolean *out_logical, GError **error)
{
        UDisksBlock *block;
        GList *partitions;
        GList *l;
        gboolean logical = FALSE;
        guint64 start = *offset;
        guint64 end;
        guint64 grain;
        guint64 sector_size = 512;
        guint64 first;
        guint64 last;
        gchar *name;

        block = get_iface (proxy, proxy->object_path, "Block", error);
        if (block == NULL)
                return FALSE;
        name = get_sysfs_name (block);
        grain = get_grain (name);
        read_sysfs_number (name, "queue/logical_block_size", &sector_size);
        g_free (name);
        first = grain;
        /* sector numbers have 32 bits */
        last = MIN (udisks_block_get_size (block), G_GUINT64_CONSTANT (0xffffffff) * MAX (sector_size, 512));
        g_object_unref (block);

        partitions = get_partitions (proxy, proxy->object_path);
        for (l = partitions; !extended && l != NULL; l = l->next) {
                guint64 p_start = udisks_partition_get_offset (l->data);
                guint64 p_end = p_start + udisks_partition_get_size (l->data);

                if (is_extended (l->data) && start >= p_start && start < p_end) {
                        logical = TRUE;
                        first = ALIGN_UP (p_start + grain);
                        last = p_end;
                }
        }
        for (l = partitions; l != NULL; l = l->next) {
                guint64 p_start = udisks_partition_get_offset (l->data);
                guint64 p_end = p_start + udisks_partition_get_size (l->data);

                if (logical != is_logical (l->data))
                        continue;
                if (p_start <= start)
                        first = MAX (first, ALIGN_UP (p_end) + (logical ? grain : 0));
                else
                        last = MIN (last, p_start - (logical ? MIN (p_start, grain) : 0));
        }
        g_list_free_full (partitions, g_object_unref);

        start = ALIGN_UP (MAX (start, first));
        /* the daemon rounds down, but a RAID component must not be smaller than the others */
        end = MIN (start + ALIGN_UP (*size), last);
        if (end < start + grain) {
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, _("There is not enough space for a partition"));
                return FALSE;
        }
        *offset = start;
        *size = end - start;
        *out_logical = logical;
        return TRUE;
}

/* As above, the size must not be rounded down if there is room */
static void
round_up_in_gpt (GduUdProxy *proxy, guint64 offset, guint64 *size)
{
        UDisksBlock *block = get_iface (proxy, proxy->object_path, "Block", NULL);
        GList *partitions;
        GList *l;
        gchar *name;
        guint64 grain;
        guint64 start;
        guint64 end;
        guint64 last;

        if (block == NULL)
                return;
        name = get_sysfs_name (block);
        grain = get_grain (name);
        g_free (name);
        last = udisks_block_get_size (block);
        /* the copy of the table */
        last -= MIN (last, MIB);
        g_object_unref (block);

        start = ALIGN_UP (MAX (offset, grain));
        end = start + ALIGN_UP (*size);
        partitions = get_partitions (proxy, proxy->object_path);
        for (l = partitions; l != NULL; l = l->next) {
                if (udisks_partition_get_offset (l->data) > offset)
                        last = MIN (last, udisks_partition_get_offset (l->data));
        }
        g_list_free_full (partitions, g_object_unref);

        if (end <= last)
                *size = ALIGN_UP (*size);
}

static gboolean
partition_create (Op *op, GError **error)
{
        GduUdProxy *proxy = op->proxy;
        UDisksPartitionTable *table;
        GVariantBuilder options;
        const gchar *type = op->str[0];
        const gchar *label = op->str[1];
        const gchar *fstype = op->str[2];
        gchar *scheme;
        gchar *short_label = NULL;
        gchar *path = NULL;
        gchar *found;
        gboolean extended = FALSE;
        gboolean logical = FALSE;
        gboolean ret = FALSE;

        table = get_iface (proxy, proxy->object_path, "PartitionTable", error);
        if (table == NULL)
                return FALSE;
        scheme = udisks_partition_table_dup_type_ (table);

        g_variant_builder_init (&options, G_VARIANT_TYPE_VARDICT);
        if (g_strcmp0 (scheme, "dos") == 0) {
                extended = is_extended_type (type);
                if (!fit_into_dos_table (proxy, extended, &op->num[0], &op->num[1], &logical, error)) {
                        g_variant_builder_clear (&options);
                        goto out;
                }
                /* left to itself, the daemon makes the fourth one a logical one */
                g_variant_builder_add (&options, "{sv}", "partition-type",
                                       g_variant_new_string (extended ? "extended" : logical ? "logical" : "primary"));
                label = "";     /* there are none in these tables */
        } else if (g_strcmp0 (scheme, "gpt") == 0) {
                round_up_in_gpt (proxy, op->num[0], &op->num[1]);
                /* there is no room for more */
                if (label != NULL && g_utf8_validate (label, -1, NULL) && g_utf8_strlen (label, -1) > 36) {
                        short_label = g_utf8_substring (label, 0, 36);
                        label = short_label;
                }
        }

        if (!udisks_partition_table_call_create_partition_sync (table, op->num[0], op->num[1],
                                                                type != NULL ? type : "",
                                                                label != NULL ? label : "",
                                                                g_variant_builder_end (&options),
                                                                &path, NULL, error))
                goto out;

        found = wait_for (proxy, wait_block_exists, path);
        if (found == NULL) {
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, _("The new partition did not appear"));
                goto out;
        }
        g_free (found);

        if (op->strv != NULL && op->strv[0] != NULL) {
                UDisksPartition *partition = get_iface (proxy, path, "Partition", error);
                gboolean flags_set;

                if (partition == NULL)
                        goto out;
                flags_set = udisks_partition_call_set_flags_sync (partition,
                                                                  flags_to_number (scheme, op->strv, 0),
                                                                  no_options (), NULL, error);
                g_object_unref (partition);
                if (!flags_set)
                        goto out;
        }

        if (!extended && fstype != NULL && *fstype != '\0') {
                if (!format (proxy, path, fstype, op->fsoptions, FALSE, error))
                        goto out;
                /* udisks 1 returned the unlocked device of an encrypted partition */
                if (get_option (op->fsoptions, "luks_encrypt") != NULL)
                        op->out_string = wait_for (proxy, wait_cleartext, path);
        }

        if (op->out_string == NULL)
                op->out_string = g_steal_pointer (&path);
        ret = TRUE;
 out:
        g_free (path);
        g_free (short_label);
        g_free (scheme);
        g_object_unref (table);
        return ret;
}

void
_gdu_ud_device_partition_create_async (GduUdProxy *proxy, guint64 offset, guint64 size,
                                       const char *type, const char *label, const char **flags,
                                       const char **options, const char *fstype, const char **fsoptions,
                                       GduUdStringReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, partition_create, REPLY_STRING, G_CALLBACK (callback), user_data);

        op->num[0] = offset;
        op->num[1] = size;
        op->str[0] = g_strdup (type);
        op->str[1] = g_strdup (label);
        op->str[2] = g_strdup (fstype);
        op->strv = g_strdupv ((gchar **) flags);
        op->fsoptions = g_strdupv ((gchar **) fsoptions);
        op_start (op);
}

static gboolean
set_busy (GError **error, const gchar *message)
{
        g_set_error_literal (error, GDU_ERROR, GDU_ERROR_BUSY, message);
        return FALSE;
}

/* udisks 2 deletes a partition also while it is in use */
static gboolean
check_not_in_use (GduUdProxy *proxy, const gchar *path, GError **error)
{
        UDisksObject *object;
        UDisksBlock *block;
        UDisksSwapspace *swapspace;
        gchar *cleartext;
        gchar *id_type = NULL;
        gchar *name;
        gchar *holders;
        GDir *dir;
        gboolean in_use;

        if (is_mounted (proxy, path))
                return set_busy (error, _("The volume is mounted"));

        cleartext = wait_cleartext (proxy, path);
        g_free (cleartext);
        if (cleartext != NULL)
                return set_busy (error, _("The encrypted volume is unlocked"));

        object = get_object (proxy, path);
        swapspace = object != NULL ? udisks_object_get_swapspace (object) : NULL;
        in_use = swapspace != NULL && udisks_swapspace_get_active (swapspace);
        g_clear_object (&swapspace);
        g_clear_object (&object);
        if (in_use)
                return set_busy (error, _("The partition is used as swap space"));

        /* also if no volume of the group is active */
        if (!is_in_no_group (proxy, path, NULL))
                return set_busy (error, _("The partition is a physical volume of a volume group"));

        block = get_iface (proxy, path, "Block", error);
        if (block == NULL)
                return FALSE;
        id_type = udisks_block_dup_id_type (block);

        /* RAID arrays, logical volumes and others that were made of it */
        name = get_sysfs_name (block);
        holders = g_build_filename ("/sys/class/block", name, "holders", NULL);
        dir = g_dir_open (holders, 0, NULL);
        in_use = dir != NULL && g_dir_read_name (dir) != NULL;
        if (dir != NULL)
                g_dir_close (dir);
        g_free (holders);
        g_free (name);
        if (in_use)
                set_busy (error, _("The partition is a part of another device that is in use"));

        /* These can be used through another device without a trace of it in the above.  Opening it like
         * this fails then.  It can need a password, so don't do it for all.
         */
        if (!in_use &&
            (g_strcmp0 (id_type, "zfs_member") == 0 || g_strcmp0 (id_type, "btrfs") == 0)) {
                GUnixFDList *fds = NULL;
                GVariant *handle = NULL;

                if (!udisks_block_call_open_for_backup_sync (block, no_options (), NULL, &handle, &fds,
                                                             NULL, error))
                        in_use = TRUE;
                g_clear_pointer (&handle, g_variant_unref);
                g_clear_object (&fds);  /* this closes it */
        }
        g_free (id_type);
        g_object_unref (block);
        return !in_use;
}

/* @path is that of the table and the offset of the partition in it */
static gchar *
wait_partition_gone (GduUdProxy *proxy, const gchar *path)
{
        const gchar *separator = strrchr (path, '@');
        gchar *table_path = g_strndup (path, separator - path);
        guint64 offset = g_ascii_strtoull (separator + 1, NULL, 10);
        GList *partitions = get_partitions (proxy, table_path);
        GList *l;
        gboolean found = FALSE;

        for (l = partitions; l != NULL; l = l->next) {
                if (udisks_partition_get_offset (l->data) == offset)
                        found = TRUE;
        }
        g_list_free_full (partitions, g_object_unref);
        g_free (table_path);
        return found ? NULL : g_strdup (path);
}

/* Deleting a logical partition gives those after it other numbers.  The kernel can't do that to one in
 * use, and then its idea of the partitions differs from the table without an error from udisks.
 */
static gboolean
check_logical_not_in_use (GduUdProxy *proxy, const gchar *table_path, guint number, GError **error)
{
        GList *partitions = get_partitions (proxy, table_path);
        GList *l;
        gboolean ret = TRUE;

        for (l = partitions; ret && l != NULL; l = l->next) {
                guint other = udisks_partition_get_number (l->data);

                if (other <= number)
                        continue;
                ret = check_not_in_use (proxy, g_dbus_proxy_get_object_path (l->data), error);
                if (!ret)
                        g_prefix_error (error, _("Logical partition %u would get another number: "), other);
        }
        g_list_free_full (partitions, g_object_unref);
        return ret;
}

/* Waits until the partitions other than the one at @deleted are there with their new numbers */
static gboolean
wait_renumbered (GduUdProxy *proxy, const gchar *table_path, GArray *offsets, guint64 deleted, GError **error)
{
        gint64 deadline = g_get_monotonic_time () + WAIT_MAX_USEC;

        for (;;) {
                GList *partitions = get_partitions (proxy, table_path);
                GList *l;
                guint found = 0;
                guint n;

                for (l = partitions; l != NULL; l = l->next) {
                        guint64 offset = udisks_partition_get_offset (l->data);

                        for (n = 0; n < offsets->len; n++) {
                                if (offset == g_array_index (offsets, guint64, n) && offset != deleted &&
                                    is_in_step (proxy, l->data))
                                        found++;
                        }
                }
                g_list_free_full (partitions, g_object_unref);

                if (found + 1 >= offsets->len)
                        return TRUE;
                if (g_get_monotonic_time () >= deadline)
                        return set_out_of_step (error);
                g_usleep (WAIT_STEP_USEC);
        }
}

static gboolean
partition_delete (Op *op, GError **error)
{
        const gchar *object_path = op->proxy->object_path;
        UDisksPartition *partition;
        GArray *offsets;
        gchar *table_path;
        gchar *where;
        GList *partitions;
        GList *l;
        guint number;
        guint64 offset;
        gboolean logical;
        gboolean has_logical = FALSE;
        gboolean ret = FALSE;

        partition = get_iface (op->proxy, object_path, "Partition", error);
        if (partition == NULL)
                return FALSE;
        table_path = udisks_partition_dup_table (partition);
        number = udisks_partition_get_number (partition);
        offset = udisks_partition_get_offset (partition);
        logical = is_logical (partition);
        where = g_strdup_printf ("%s@%" G_GUINT64_FORMAT, table_path, offset);

        offsets = g_array_new (FALSE, FALSE, sizeof (guint64));
        partitions = get_partitions (op->proxy, table_path);
        for (l = partitions; l != NULL; l = l->next) {
                guint64 other_offset = udisks_partition_get_offset (l->data);

                g_array_append_val (offsets, other_offset);
                if (is_logical (l->data))
                        has_logical = TRUE;
        }
        g_list_free_full (partitions, g_object_unref);

        if (has_logical && (is_extended (partition) ||
                            (!logical && !is_set (udisks_partition_get_type_ (partition))))) {
                set_busy (error, _("The extended partition contains logical partitions. Delete these first."));
                goto out;
        }

        if (!check_in_step (op->proxy, error) ||
            !check_not_in_use (op->proxy, object_path, error) ||
            (logical && !check_logical_not_in_use (op->proxy, table_path, number, error)))
                goto out;

        ret = udisks_partition_call_delete_sync (partition, no_options (), NULL, error) &&
              wait_or_fail (op->proxy, wait_partition_gone, where, error) &&
              (!logical || wait_renumbered (op->proxy, table_path, offsets, offset, error));
 out:
        g_array_unref (offsets);
        g_free (where);
        g_free (table_path);
        g_object_unref (partition);
        return ret;
}

void
_gdu_ud_device_partition_delete_async (GduUdProxy *proxy, const char **options,
                                       GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, partition_delete, REPLY_VOID, G_CALLBACK (callback), user_data);
        UDisksObject *object = get_object (proxy, proxy->object_path);
        UDisksPartition *partition = object != NULL ? udisks_object_peek_partition (object) : NULL;

        op->renumbers = partition != NULL && is_logical (partition);
        g_clear_object (&object);
        op_start (op);
}

static gboolean
partition_modify (Op *op, GError **error)
{
        UDisksPartition *partition;
        gchar *table_path;
        gchar *scheme;
        gchar *old_type = NULL;
        gchar *old_name = NULL;
        guint64 old_flags;
        guint64 new_flags;
        gboolean ret = FALSE;

        partition = get_iface (op->proxy, op->proxy->object_path, "Partition", error);
        if (partition == NULL)
                return FALSE;

        if (!check_in_step (op->proxy, error)) {
                g_object_unref (partition);
                return FALSE;
        }

        table_path = udisks_partition_dup_table (partition);
        scheme = get_table_type (op->proxy, table_path, error);
        if (scheme == NULL)
                goto out;

        old_type = udisks_partition_dup_type_ (partition);
        if (op->str[0] != NULL && *op->str[0] != '\0' &&
            g_ascii_strcasecmp (op->str[0], old_type != NULL ? old_type : "") != 0) {
                if (!udisks_partition_call_set_type_sync (partition, op->str[0], no_options (), NULL, error))
                        goto out;
        }

        old_name = udisks_partition_dup_name (partition);
        if (strcmp (scheme, "gpt") == 0 && op->str[1] != NULL &&
            strcmp (op->str[1], old_name != NULL ? old_name : "") != 0) {
                if (!udisks_partition_call_set_name_sync (partition, op->str[1], no_options (), NULL, error))
                        goto out;
        }

        old_flags = udisks_partition_get_flags (partition);
        new_flags = flags_to_number (scheme, op->strv, old_flags);
        if (new_flags != old_flags) {
                if (!udisks_partition_call_set_flags_sync (partition, new_flags, no_options (), NULL, error))
                        goto out;
        }
        ret = TRUE;
 out:
        g_free (old_name);
        g_free (old_type);
        g_free (scheme);
        g_free (table_path);
        g_object_unref (partition);
        return ret;
}

void
_gdu_ud_device_partition_modify_async (GduUdProxy *proxy, const char *type, const char *label,
                                       const char **flags,
                                       GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, partition_modify, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (type);
        op->str[1] = g_strdup (label);
        op->strv = g_strdupv ((gchar **) flags);
        op_start (op);
}

static gboolean
partition_table_create (Op *op, GError **error)
{
        const gchar *scheme = op->str[0];

        if (g_strcmp0 (scheme, "mbr") == 0) {
                scheme = "dos";
        } else if (g_strcmp0 (scheme, "none") == 0) {
                scheme = "empty";
        } else if (g_strcmp0 (scheme, "gpt") != 0) {
                g_set_error (error, GDU_ERROR, GDU_ERROR_NOT_SUPPORTED,
                             _("Partition tables of type %s can't be created"), scheme);
                return FALSE;
        }
        return check_in_no_group (op->proxy, op->proxy->object_path, error) &&
               format (op->proxy, op->proxy->object_path, scheme, NULL, FALSE, error);
}

void
_gdu_ud_device_partition_table_create_async (GduUdProxy *proxy, const char *scheme, const char **options,
                                             GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, partition_table_create, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (scheme);
        op_start (op);
}

/* ---------------------------------------------------------------------------------------------------- */
/* Encryption */

static gboolean
luks_unlock (Op *op, GError **error)
{
        UDisksEncrypted *encrypted;
        gchar *path = NULL;
        gboolean ret;

        encrypted = get_iface (op->proxy, op->proxy->object_path, "Encrypted", error);
        if (encrypted == NULL)
                return FALSE;
        ret = udisks_encrypted_call_unlock_sync (encrypted, op->str[0], no_options (), &path, NULL, error);
        g_object_unref (encrypted);
        if (ret) {
                g_free (wait_for (op->proxy, wait_cleartext, op->proxy->object_path));
                op->out_string = path;
        }
        return ret;
}

void
_gdu_ud_device_luks_unlock_async (GduUdProxy *proxy, const char *secret, const char **options,
                                  GduUdStringReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, luks_unlock, REPLY_STRING, G_CALLBACK (callback), user_data);

        op->str[0] = dup_str (secret);
        op_start (op);
}

static gboolean
luks_lock (Op *op, GError **error)
{
        UDisksEncrypted *encrypted;
        gboolean ret;

        encrypted = get_iface (op->proxy, op->proxy->object_path, "Encrypted", error);
        if (encrypted == NULL)
                return FALSE;
        ret = udisks_encrypted_call_lock_sync (encrypted, no_options (), NULL, error);
        g_object_unref (encrypted);
        if (ret)
                ret = wait_or_fail (op->proxy, wait_locked, op->proxy->object_path, error);
        return ret;
}

void
_gdu_ud_device_luks_lock_async (GduUdProxy *proxy, const char **options,
                                GduUdReply callback, gpointer user_data)
{
        op_start (op_new (proxy, luks_lock, REPLY_VOID, G_CALLBACK (callback), user_data));
}

static gboolean
luks_change_passphrase (Op *op, GError **error)
{
        UDisksEncrypted *encrypted;
        gboolean ret;

        encrypted = get_iface (op->proxy, op->proxy->object_path, "Encrypted", error);
        if (encrypted == NULL)
                return FALSE;
        ret = udisks_encrypted_call_change_passphrase_sync (encrypted, op->str[0], op->str[1],
                                                            no_options (), NULL, error);
        g_object_unref (encrypted);
        return ret;
}

void
_gdu_ud_device_luks_change_passphrase_async (GduUdProxy *proxy, const char *old_secret,
                                             const char *new_secret,
                                             GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, luks_change_passphrase, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = dup_str (old_secret);
        op->str[1] = dup_str (new_secret);
        op_start (op);
}

/* ---------------------------------------------------------------------------------------------------- */
/* Drives */

static gboolean
drive_eject (Op *op, GError **error)
{
        UDisksDrive *drive;
        gboolean ret;

        drive = get_drive_iface (op->proxy, "Drive", error);
        if (drive == NULL)
                return FALSE;
        ret = udisks_drive_call_eject_sync (drive, no_options (), NULL, error);
        g_object_unref (drive);
        return ret;
}

void
_gdu_ud_device_drive_eject_async (GduUdProxy *proxy, const char **options,
                                  GduUdReply callback, gpointer user_data)
{
        op_start (op_new (proxy, drive_eject, REPLY_VOID, G_CALLBACK (callback), user_data));
}

static gboolean
drive_detach (Op *op, GError **error)
{
        UDisksDrive *drive;
        gboolean ret;

        drive = get_drive_iface (op->proxy, "Drive", error);
        if (drive == NULL)
                return FALSE;
        ret = udisks_drive_call_power_off_sync (drive, no_options (), NULL, error);
        g_object_unref (drive);
        return ret;
}

void
_gdu_ud_device_drive_detach_async (GduUdProxy *proxy, const char **options,
                                   GduUdReply callback, gpointer user_data)
{
        op_start (op_new (proxy, drive_detach, REPLY_VOID, G_CALLBACK (callback), user_data));
}

static gboolean
drive_poll_media (Op *op, GError **error)
{
        UDisksBlock *block;
        gboolean ret;

        block = get_iface (op->proxy, op->proxy->object_path, "Block", error);
        if (block == NULL)
                return FALSE;
        ret = udisks_block_call_rescan_sync (block, no_options (), NULL, error);
        g_object_unref (block);
        return ret;
}

void
_gdu_ud_device_drive_poll_media_async (GduUdProxy *proxy, GduUdReply callback, gpointer user_data)
{
        op_start (op_new (proxy, drive_poll_media, REPLY_VOID, G_CALLBACK (callback), user_data));
}

static gboolean
drive_ata_smart_refresh_data (Op *op, GError **error)
{
        UDisksDriveAta *ata;
        gboolean ret;

        ata = get_drive_iface (op->proxy, "Drive.Ata", error);
        if (ata == NULL)
                return FALSE;
        ret = udisks_drive_ata_call_smart_update_sync (ata, no_options (), NULL, error);
        g_object_unref (ata);
        return ret;
}

void
_gdu_ud_device_drive_ata_smart_refresh_data_async (GduUdProxy *proxy, const char **options,
                                                   GduUdReply callback, gpointer user_data)
{
        op_start (op_new (proxy, drive_ata_smart_refresh_data, REPLY_VOID, G_CALLBACK (callback), user_data));
}

static gboolean
drive_ata_smart_initiate_selftest (Op *op, GError **error)
{
        UDisksDriveAta *ata;
        gboolean ret;

        ata = get_drive_iface (op->proxy, "Drive.Ata", error);
        if (ata == NULL)
                return FALSE;
        ret = udisks_drive_ata_call_smart_selftest_start_sync (ata, op->str[0], no_options (), NULL, error);
        g_object_unref (ata);
        return ret;
}

void
_gdu_ud_device_drive_ata_smart_initiate_selftest_async (GduUdProxy *proxy, const char *test,
                                                        const gchar **options,
                                                        GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, drive_ata_smart_initiate_selftest, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (test);
        op_start (op);
}

GVariant *
_gdu_ud_device_drive_ata_smart_get_attributes (GduUdProxy *proxy, GError **error)
{
        UDisksDriveAta *ata;
        GVariant *ret = NULL;

        ata = get_drive_iface (proxy, "Drive.Ata", error);
        if (ata == NULL)
                return NULL;
        udisks_drive_ata_call_smart_get_attributes_sync (ata, no_options (), &ret, NULL, error);
        g_object_unref (ata);
        return ret;
}

/* ---------------------------------------------------------------------------------------------------- */
/* Benchmark. udisks 2 only opens the device; the measuring is the same as in the helper of udisks 1. */

#define NUM_TRANSFER_RATE_SAMPLES 200
#define NUM_ACCESS_TIME_SAMPLES   1000
#define MAX_SAMPLE_SIZE           (100 * 1024 * 1024)
#define MIN_SAMPLE_SIZE           (1024 * 1024)

typedef struct
{
        GduUdProxy *proxy;
        GduPool *pool;
        gdouble percentage;
} BenchmarkProgress;

static gboolean
benchmark_progress_in_main (gpointer user_data)
{
        BenchmarkProgress *p = user_data;

        if (p->proxy->benchmark_running) {
                p->proxy->benchmark_percentage = p->percentage;
                _gdu_pool_resync (p->pool);
        }
        _gdu_ud_proxy_free (p->proxy);
        g_object_unref (p->pool);
        g_free (p);
        return FALSE;
}

typedef struct
{
        Op *op;
        int fd;
        guint64 size;
        gsize page_size;
        guchar *buffer;
        gint64 last_report;
        guint task;
        guint num_tasks;
} Benchmark;

/* Returns FALSE if cancelled */
static gboolean
benchmark_step (Benchmark *b, guint n, guint num_samples, GError **error)
{
        gint64 now = g_get_monotonic_time ();

        if (now - b->last_report > G_USEC_PER_SEC / 2) {
                BenchmarkProgress *p = g_new0 (BenchmarkProgress, 1);

                b->last_report = now;
                p->proxy = proxy_ref (b->op->proxy);
                p->pool = g_object_ref (b->op->pool);
                p->percentage = 100.0 * (b->task + (gdouble) n / num_samples) / b->num_tasks;
                g_main_context_invoke_full (NULL, G_PRIORITY_DEFAULT, benchmark_progress_in_main, p, NULL);
        }
        if (g_cancellable_is_cancelled (b->op->cancellable)) {
                g_set_error (error, GDU_ERROR, GDU_ERROR_CANCELLED, _("The benchmark was cancelled"));
                return FALSE;
        }
        return TRUE;
}

/* Returns the number of bytes, less than @length at the end of the device, or -1 */
static gssize
transfer (Benchmark *b, gboolean write_it, guint64 offset, gsize length, GError **error)
{
        gsize done = 0;

        while (done < length) {
                gssize n;

                if (write_it)
                        n = pwrite (b->fd, b->buffer + done, length - done, offset + done);
                else
                        n = pread (b->fd, b->buffer + done, length - done, offset + done);
                if (n < 0 && errno == EINTR)
                        continue;
                if (n < 0) {
                        g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED,
                                     write_it ? _("Error writing at offset %" G_GUINT64_FORMAT ": %s")
                                              : _("Error reading at offset %" G_GUINT64_FORMAT ": %s"),
                                     offset + done, g_strerror (errno));
                        return -1;
                }
                if (n == 0)
                        break;
                done += n;
        }
        return done;
}

static void
add_sample (GPtrArray *samples, guint64 offset, gdouble value)
{
        GduBenchmarkSample *sample = g_new0 (GduBenchmarkSample, 1);

        sample->offset = offset;
        sample->value = value;
        g_ptr_array_add (samples, sample);
}

static gboolean
measure_transfer_rate (Benchmark *b, gboolean write_it, gsize sample_size, GPtrArray *samples, GError **error)
{
        guint n;

        for (n = 0; n < NUM_TRANSFER_RATE_SAMPLES; n++) {
                guint64 offset = (guint64) ((gdouble) n / NUM_TRANSFER_RATE_SAMPLES * b->size);
                gint64 begin;
                gint64 usec;
                gssize length;

                if (!benchmark_step (b, n, NUM_TRANSFER_RATE_SAMPLES, error))
                        return FALSE;

                offset &= ~((guint64) b->page_size - 1);

                if (write_it) {
                        /* What gets written is what is there already, so nothing is lost. The device is
                         * open for exclusive use, so nothing else can write in between.
                         */
                        length = transfer (b, FALSE, offset, sample_size, error);
                        if (length < 0)
                                return FALSE;
                } else {
                        /* get the disk to spin and the head to the right place */
                        if (transfer (b, FALSE, offset, b->page_size, error) < 0)
                                return FALSE;
                        length = sample_size;
                }

                begin = g_get_monotonic_time ();
                length = transfer (b, write_it, offset, length, error);
                if (length < 0)
                        return FALSE;
                if (write_it && fsync (b->fd) != 0) {
                        g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED,
                                     _("Error writing at offset %" G_GUINT64_FORMAT ": %s"),
                                     offset, g_strerror (errno));
                        return FALSE;
                }
                usec = MAX (g_get_monotonic_time () - begin, 1);
                if (length > 0)
                        add_sample (samples, offset, length * (gdouble) G_USEC_PER_SEC / usec);
        }
        b->task++;
        return TRUE;
}

static gboolean
measure_access_time (Benchmark *b, GPtrArray *samples, GError **error)
{
        GRand *rand;
        guint n;
        gboolean ret = FALSE;

        /* the same places each time, to make the results comparable */
        rand = g_rand_new_with_seed (42);
        for (n = 0; n < NUM_ACCESS_TIME_SAMPLES; n++) {
                guint64 offset;
                gint64 begin;

                if (!benchmark_step (b, n, NUM_ACCESS_TIME_SAMPLES, error))
                        goto out;
                offset = (guint64) g_rand_double_range (rand, 0, (gdouble) (b->size - b->page_size));
                offset &= ~((guint64) b->page_size - 1);
                begin = g_get_monotonic_time ();
                if (transfer (b, FALSE, offset, b->page_size, error) < 0)
                        goto out;
                add_sample (samples, offset, (g_get_monotonic_time () - begin) / (gdouble) G_USEC_PER_SEC);
        }
        b->task++;
        ret = TRUE;
 out:
        g_rand_free (rand);
        return ret;
}

static gboolean
drive_benchmark (Op *op, GError **error)
{
        UDisksBlock *block;
        GVariantBuilder options;
        GVariant *fd_index = NULL;
        GUnixFDList *fd_list = NULL;
        Benchmark b = { 0 };
        gsize sample_size;
        gint64 begin;
        gdouble secs;
        guint n;
        gboolean ret = FALSE;

        b.op = op;
        b.fd = -1;
        b.num_tasks = op->flag ? 3 : 2;
        b.page_size = sysconf (_SC_PAGESIZE);
        for (n = 0; n < G_N_ELEMENTS (op->out_array); n++)
                op->out_array[n] = g_ptr_array_new_with_free_func (g_free);

        block = get_iface (op->proxy, op->proxy->object_path, "Block", error);
        if (block == NULL)
                return FALSE;
        b.size = udisks_block_get_size (block);

        g_variant_builder_init (&options, G_VARIANT_TYPE_VARDICT);
        if (op->flag)
                g_variant_builder_add (&options, "{sv}", "writable", g_variant_new_boolean (TRUE));
        if (!udisks_block_call_open_for_benchmark_sync (block, g_variant_builder_end (&options), NULL,
                                                        &fd_index, &fd_list, NULL, error))
                goto out;
        b.fd = g_unix_fd_list_get (fd_list, g_variant_get_handle (fd_index), error);
        if (b.fd < 0)
                goto out;

        if (b.size < MIN_SAMPLE_SIZE) {
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, _("The device is too small to benchmark"));
                goto out;
        }
        /* no sample may run into the next one */
        sample_size = MIN (MAX_SAMPLE_SIZE, MAX (b.size / NUM_TRANSFER_RATE_SAMPLES, MIN_SAMPLE_SIZE));
        sample_size &= ~(b.page_size - 1);
        if (posix_memalign ((void **) &b.buffer, b.page_size, sample_size) != 0) {
                b.buffer = NULL;
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, "%s", g_strerror (ENOMEM));
                goto out;
        }

        /* see how long one sample takes, and make them smaller if all would take over 30 seconds */
        begin = g_get_monotonic_time ();
        if (transfer (&b, FALSE, 0, sample_size, error) < 0)
                goto out;
        secs = (g_get_monotonic_time () - begin) / (gdouble) G_USEC_PER_SEC * NUM_TRANSFER_RATE_SAMPLES;
        if (secs > 30.0) {
                sample_size = (gsize) (sample_size * 30.0 / secs) & ~(b.page_size - 1);
                if (sample_size < MIN_SAMPLE_SIZE)
                        sample_size = MIN_SAMPLE_SIZE;
        }

        if (!measure_transfer_rate (&b, FALSE, sample_size, op->out_array[0], error))
                goto out;
        if (op->flag && !measure_transfer_rate (&b, TRUE, sample_size, op->out_array[1], error))
                goto out;
        if (!measure_access_time (&b, op->out_array[2], error))
                goto out;
        ret = TRUE;
 out:
        free (b.buffer);
        if (b.fd >= 0)
                close (b.fd);
        if (fd_index != NULL)
                g_variant_unref (fd_index);
        g_clear_object (&fd_list);
        g_object_unref (block);
        return ret;
}

void
_gdu_ud_device_drive_benchmark_async (GduUdProxy *proxy, gboolean do_write_benchmark, const gchar **options,
                                      GduUdBenchmarkReply callback, gpointer user_data)
{
        Op *op;

        if (proxy->benchmark_running) {
                callback (proxy, NULL, NULL, NULL,
                          g_error_new (GDU_ERROR, GDU_ERROR_BUSY, _("A benchmark is already running")),
                          user_data);
                return;
        }

        op = op_new (proxy, drive_benchmark, REPLY_BENCHMARK, G_CALLBACK (callback), user_data);
        op->flag = do_write_benchmark;
        op->cancellable = g_cancellable_new ();
        proxy->benchmark_running = TRUE;
        proxy->benchmark_percentage = 0.0;
        proxy->benchmark_cancellable = g_object_ref (op->cancellable);
        op_start (op);
        _gdu_pool_resync (op->pool);
}

/* ---------------------------------------------------------------------------------------------------- */
/* Jobs */

static gboolean
job_cancel (Op *op, GError **error)
{
        UDisksJob *job;
        gboolean ret;

        /* str[0] was looked up when the operation was started */
        job = get_iface (op->proxy, op->str[0], "Job", error);
        if (job == NULL)
                return FALSE;
        ret = udisks_job_call_cancel_sync (job, no_options (), NULL, error);
        g_object_unref (job);
        return ret;
}

static gboolean
nothing_to_do (Op *op, GError **error)
{
        return TRUE;
}

void
_gdu_ud_device_job_cancel_async (GduUdProxy *proxy, GduUdReply callback, gpointer user_data)
{
        GduUdSnapshot *s;
        UDisksObject *object;
        UDisksJob *job;
        Op *op;

        if (proxy->benchmark_running) {
                g_cancellable_cancel (proxy->benchmark_cancellable);
                op_start (op_new (proxy, nothing_to_do, REPLY_VOID, G_CALLBACK (callback), user_data));
                return;
        }

        op = op_new (proxy, job_cancel, REPLY_VOID, G_CALLBACK (callback), user_data);
        op->harmless = TRUE;
        s = _gdu_ud_snapshot_new (proxy->client);
        object = lookup (s->path_to_object, proxy->object_path);
        job = object != NULL ? find_job (s, object) : NULL;
        if (job != NULL)
                op->str[0] = g_strdup (g_dbus_proxy_get_object_path (G_DBUS_PROXY (job)));
        _gdu_ud_snapshot_free (s);
        op_start (op);
}

/* ---------------------------------------------------------------------------------------------------- */
/* RAID */

static gboolean
linux_md_stop (Op *op, GError **error)
{
        UDisksMDRaid *raid;
        gchar *path = NULL;
        gboolean ret = FALSE;

        raid = get_array_iface (op->proxy, &path, error);
        if (raid != NULL) {
                ret = udisks_mdraid_call_stop_sync (raid, no_options (), NULL, error);
                g_object_unref (raid);
                if (ret)
                        ret = wait_or_fail (op->proxy, wait_array_stopped, path, error);
        }
        g_free (path);
        return ret;
}

void
_gdu_ud_device_linux_md_stop_async (GduUdProxy *proxy, const char **options,
                                    GduUdReply callback, gpointer user_data)
{
        op_start (op_new (proxy, linux_md_stop, REPLY_VOID, G_CALLBACK (callback), user_data));
}

static gboolean
linux_md_check (Op *op, GError **error)
{
        UDisksMDRaid *raid;
        gchar *path = NULL;
        const gchar *action = "check";
        guint n;
        gboolean ret = FALSE;

        for (n = 0; op->strv != NULL && op->strv[n] != NULL; n++) {
                if (strcmp (op->strv[n], "repair") == 0)
                        action = "repair";
        }

        /* This starts it; how it is getting on shows in the properties of the array */
        raid = get_array_iface (op->proxy, &path, error);
        if (raid != NULL) {
                ret = udisks_mdraid_call_request_sync_action_sync (raid, action, no_options (), NULL, error);
                g_object_unref (raid);
        }
        g_free (path);
        return ret;
}

void
_gdu_ud_device_linux_md_check_async (GduUdProxy *proxy, const char **options,
                                     GduUdUint64Reply callback, gpointer user_data)
{
        Op *op = op_new (proxy, linux_md_check, REPLY_UINT64, G_CALLBACK (callback), user_data);

        op->strv = g_strdupv ((gchar **) options);
        op_start (op);
}

static gchar **
ptr_array_dup_to_strv (GPtrArray *a)
{
        GPtrArray *copy = g_ptr_array_new ();
        guint n;

        for (n = 0; n < a->len; n++)
                g_ptr_array_add (copy, g_strdup (a->pdata[n]));
        return ptr_array_to_strv (copy, FALSE);
}

/* Whether a device can be erased to make it a part of a RAID array or a volume group */
static gboolean
check_can_become_member (GduUdProxy *proxy, const gchar *path, GError **error)
{
        UDisksObject *object;
        gboolean has_table;

        if (!check_not_in_use (proxy, path, error))
                return FALSE;
        object = get_object (proxy, path);
        has_table = object != NULL && udisks_object_peek_partition_table (object) != NULL;
        g_clear_object (&object);
        if (has_table)
                return set_busy (error, _("The device has partitions"));
        return TRUE;
}

static gboolean
linux_md_add_spare (Op *op, GError **error)
{
        UDisksMDRaid *raid;
        gchar *path = NULL;
        gboolean ret = FALSE;

        if (!check_can_become_member (op->proxy, op->str[0], error))
                return FALSE;
        raid = get_array_iface (op->proxy, &path, error);
        if (raid != NULL) {
                ret = udisks_mdraid_call_add_device_sync (raid, op->str[0], no_options (), NULL, error);
                g_object_unref (raid);
        }
        g_free (path);
        return ret;
}

void
_gdu_ud_device_linux_md_add_spare_async (GduUdProxy *proxy, const char *component, const char **options,
                                         GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, linux_md_add_spare, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (component);
        op_add_device (op, component);
        op_start (op);
}

/* udisks 2 can add a device to an array, but not have it hold data.  A program that runs as root does. */
static gboolean
grow_array (const gchar *name, guint num_devices, GError **error)
{
        gchar *number = g_strdup_printf ("%u", num_devices);
        gchar *argv[5];
        gchar *message = NULL;
        gint status = 0;
        guint n = 0;
        gboolean ret;

        if (geteuid () != 0)
                argv[n++] = "pkexec";
        argv[n++] = GDU_GROW_ARRAY;
        argv[n++] = (gchar *) name;
        argv[n++] = number;
        argv[n] = NULL;
        ret = g_spawn_sync ("/", argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL, NULL, NULL,
                            NULL, &message, &status, error);
        if (ret && !(WIFEXITED (status) && WEXITSTATUS (status) == 0)) {
                ret = FALSE;
                if (geteuid () != 0 && WIFEXITED (status) &&
                    (WEXITSTATUS (status) == 126 || WEXITSTATUS (status) == 127))
                        g_set_error (error, GDU_ERROR, GDU_ERROR_PERMISSION_DENIED,
                                     _("Not authorized to expand the RAID array"));
                else
                        g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, "%s",
                                     message != NULL ? g_strstrip (message) : "");
        }
        g_free (message);
        g_free (number);
        return ret;
}

static gboolean
is_expandable (UDisksMDRaid *raid, GError **error)
{
        gchar *level = udisks_mdraid_dup_level (raid);
        gchar *action = udisks_mdraid_dup_sync_action (raid);
        gboolean ret = FALSE;

        if (g_strcmp0 (level, "raid4") != 0 && g_strcmp0 (level, "raid5") != 0 && g_strcmp0 (level, "raid6") != 0)
                g_set_error (error, GDU_ERROR, GDU_ERROR_NOT_SUPPORTED,
                             _("Only RAID-4, RAID-5 and RAID-6 arrays can be expanded"));
        else if (udisks_mdraid_get_degraded (raid) > 0)
                set_busy (error, _("The array is degraded. Repair it before you expand it."));
        else if (action != NULL && *action != '\0' && strcmp (action, "idle") != 0)
                set_busy (error, _("The array is being synchronized. Try again when that is done."));
        else
                ret = TRUE;
        g_free (action);
        g_free (level);
        return ret;
}

static gboolean
linux_md_expand (Op *op, GError **error)
{
        UDisksMDRaid *raid;
        UDisksBlock *block = NULL;
        gchar *path = NULL;
        gchar *name = NULL;
        gint64 deadline;
        guint num_devices = 0;
        guint num_new;
        guint num_added = 0;
        guint n;
        gboolean ret;

        raid = get_array_iface (op->proxy, &path, error);
        if (raid == NULL)
                goto out;
        block = get_iface (op->proxy, op->proxy->object_path, "Block", error);
        ret = block != NULL && is_expandable (raid, error);
        num_new = g_strv_length (op->strv);
        for (n = 0; ret && n < num_new; n++)
                ret = check_can_become_member (op->proxy, op->strv[n], error);
        if (!ret)
                goto out;
        name = get_sysfs_name (block);
        num_devices = udisks_mdraid_get_num_devices (raid) + num_new;

        while (ret && num_added < num_new) {
                ret = udisks_mdraid_call_add_device_sync (raid, op->strv[num_added], no_options (), NULL, error);
                if (ret)
                        num_added++;
        }
        ret = ret && grow_array (name, num_devices, error);
        if (!ret) {
                if (num_added > 0)
                        g_prefix_error (error, _("The new disks are spares of the array now, but it was not "
                                                 "expanded. Remove them from it to try again. "));
                num_devices = 0;
                goto out;
        }
        deadline = g_get_monotonic_time () + WAIT_MAX_USEC;
        while (udisks_mdraid_get_num_devices (raid) != num_devices && g_get_monotonic_time () < deadline)
                g_usleep (WAIT_STEP_USEC);
 out:
        g_free (name);
        g_free (path);
        g_clear_object (&block);
        g_clear_object (&raid);
        return num_devices > 0;
}

void
_gdu_ud_device_linux_md_expand_async (GduUdProxy *proxy, GPtrArray *components,
                                      GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, linux_md_expand, REPLY_VOID, G_CALLBACK (callback), user_data);
        guint n;

        op->strv = ptr_array_dup_to_strv (components);
        for (n = 0; n < components->len; n++)
                op_add_device (op, components->pdata[n]);
        op_start (op);
}

static gboolean
linux_md_remove_component (Op *op, GError **error)
{
        UDisksMDRaid *raid;
        gchar *path = NULL;
        GVariantBuilder options;
        gboolean ret = FALSE;

        raid = get_array_iface (op->proxy, &path, error);
        if (raid != NULL) {
                g_variant_builder_init (&options, G_VARIANT_TYPE_VARDICT);
                /* as udisks 1 did, so that it doesn't come back as a part of the array */
                g_variant_builder_add (&options, "{sv}", "wipe", g_variant_new_boolean (TRUE));
                ret = udisks_mdraid_call_remove_device_sync (raid, op->str[0], g_variant_builder_end (&options),
                                                             NULL, error);
                g_object_unref (raid);
        }
        g_free (path);
        return ret;
}

void
_gdu_ud_device_linux_md_remove_component_async (GduUdProxy *proxy, const char *component,
                                                const char **options,
                                                GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, linux_md_remove_component, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (component);
        op_add_device (op, component);
        op_start (op);
}

static gboolean
finish_with_array_block (Op *op, const gchar *path, GError **error)
{
        op->out_string = wait_for (op->proxy, wait_array_block, path);
        if (op->out_string == NULL)
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, _("The RAID array did not appear"));
        return op->out_string != NULL;
}

static gboolean
linux_md_start (Op *op, GError **error)
{
        UDisksBlock *block;
        UDisksMDRaid *raid;
        GVariantBuilder options;
        gchar *path;
        gboolean ret = FALSE;

        if (op->strv == NULL || op->strv[0] == NULL) {
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, _("The RAID array has no components"));
                return FALSE;
        }
        block = get_iface (op->proxy, op->strv[0], "Block", error);
        if (block == NULL)
                return FALSE;
        path = udisks_block_dup_mdraid_member (block);
        g_object_unref (block);

        raid = is_set (path) ? get_iface (op->proxy, path, "MDRaid", error) : NULL;
        if (raid != NULL) {
                g_variant_builder_init (&options, G_VARIANT_TYPE_VARDICT);
                /* the application has asked the user if components are missing */
                g_variant_builder_add (&options, "{sv}", "start-degraded", g_variant_new_boolean (TRUE));
                ret = udisks_mdraid_call_start_sync (raid, g_variant_builder_end (&options), NULL, error) &&
                        finish_with_array_block (op, path, error);
                g_object_unref (raid);
        } else if (error != NULL && *error == NULL) {
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, _("The device is not part of a RAID array"));
        }
        g_free (path);
        return ret;
}

void
_gdu_ud_pool_linux_md_start_async (GduUdProxy *proxy, GPtrArray *components, const char **options,
                                   GduUdStringReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, linux_md_start, REPLY_STRING, G_CALLBACK (callback), user_data);
        guint n;

        op->strv = ptr_array_dup_to_strv (components);
        for (n = 0; n < components->len; n++)
                op_add_device (op, components->pdata[n]);
        op_start (op);
}

static gboolean
linux_md_create (Op *op, GError **error)
{
        UDisksManager *manager;
        gchar *path = NULL;
        guint64 chunk = op->num[0];
        gboolean ret;
        guint n;

        for (n = 0; op->strv[n] != NULL; n++) {
                if (!check_can_become_member (op->proxy, op->strv[n], error))
                        return FALSE;
        }
        if (g_strcmp0 (op->str[0], "raid1") == 0)
                chunk = 0;      /* a mirror has none, and udisks insists */

        manager = get_iface (op->proxy, "/org/freedesktop/UDisks2/Manager", "Manager", error);
        if (manager == NULL)
                return FALSE;
        ret = udisks_manager_call_mdraid_create_sync (manager, (const gchar * const *) op->strv,
                                                      op->str[0], op->str[1], chunk, no_options (),
                                                      &path, NULL, error) &&
                finish_with_array_block (op, path, error);
        g_object_unref (manager);
        g_free (path);
        return ret;
}

void
_gdu_ud_pool_linux_md_create_async (GduUdProxy *proxy, GPtrArray *components, const char *level,
                                    guint64 stripe_size, const char *name, const char **options,
                                    GduUdStringReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, linux_md_create, REPLY_STRING, G_CALLBACK (callback), user_data);
        guint n;

        op->strv = ptr_array_dup_to_strv (components);
        for (n = 0; n < components->len; n++)
                op_add_device (op, components->pdata[n]);
        op->str[0] = g_strdup (level);
        op->str[1] = dup_str (name);
        op->num[0] = stripe_size;
        op_start (op);
}

/* ---------------------------------------------------------------------------------------------------- */
/* LVM.  Groups and volumes are found by their UUIDs, since their paths contain their names. */

static gboolean
call_lvm (GDBusProxy *proxy, const gchar *method, GVariant *parameters, gchar **out_path, GError **error)
{
        GVariant *result;

        result = g_dbus_proxy_call_sync (proxy, method, parameters, G_DBUS_CALL_FLAGS_NONE, G_MAXINT, NULL, error);
        if (result == NULL)
                return FALSE;
        if (out_path != NULL)
                g_variant_get (result, "(o)", out_path);
        g_variant_unref (result);
        return TRUE;
}

static GList *
get_objects (GduUdProxy *proxy)
{
        return g_dbus_object_manager_get_objects (udisks_client_get_object_manager (proxy->client));
}

static GDBusProxy *
find_group (GduUdProxy *proxy, const gchar *uuid, GError **error)
{
        GList *objects = get_objects (proxy);
        GList *l;
        GDBusProxy *ret = NULL;

        for (l = objects; l != NULL && ret == NULL; l = l->next) {
                GDBusProxy *group = get_lvm_iface (UDISKS_OBJECT (l->data), "VolumeGroup");
                gchar *group_uuid = dup_lvm_string (group, "UUID");

                if (group != NULL && *group_uuid != '\0' && g_strcmp0 (group_uuid, uuid) == 0)
                        ret = g_object_ref (group);
                g_free (group_uuid);
                g_clear_object (&group);
        }
        g_list_free_full (objects, g_object_unref);
        if (ret == NULL)
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, _("The volume group is no longer there"));
        return ret;
}

/* The volumes or the devices of a group, to be freed with g_list_free_full(..., g_object_unref) */
static GList *
get_members (GduUdProxy *proxy, GDBusProxy *group, const gchar *interface)
{
        GList *objects = get_objects (proxy);
        GList *ret = get_group_members (objects, interface, g_dbus_proxy_get_object_path (group));

        g_list_free_full (objects, g_object_unref);
        return ret;
}

static GDBusProxy *
find_volume (GduUdProxy *proxy, const gchar *group_uuid, const gchar *uuid, GError **error)
{
        GDBusProxy *group = find_group (proxy, group_uuid, error);
        GDBusProxy *ret = NULL;
        GList *volumes;
        GList *l;

        if (group == NULL)
                return NULL;
        volumes = get_members (proxy, group, "LogicalVolume");
        for (l = volumes; l != NULL && ret == NULL; l = l->next) {
                gchar *volume_uuid = dup_lvm_string (l->data, "UUID");

                if (*volume_uuid != '\0' && g_strcmp0 (volume_uuid, uuid) == 0)
                        ret = g_object_ref (l->data);
                g_free (volume_uuid);
        }
        g_list_free_full (volumes, g_object_unref);
        g_object_unref (group);
        if (ret == NULL)
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, _("The logical volume is no longer there"));
        return ret;
}

/* The daemon only shows what an operation did after it has looked at the group again */
typedef gboolean (*LvmCheckFunc) (GduUdProxy *proxy, const gchar *a, const gchar *b);

static gboolean
wait_lvm (GduUdProxy *proxy, LvmCheckFunc func, const gchar *a, const gchar *b, GError **error)
{
        gint64 deadline = g_get_monotonic_time () + WAIT_MAX_USEC;
        gboolean ret;

        while (!(ret = func (proxy, a, b)) && g_get_monotonic_time () < deadline)
                g_usleep (WAIT_STEP_USEC);
        if (!ret)
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED,
                             _("The volume group does not show the result of the operation"));
        return ret;
}

static gboolean
is_group_named (GduUdProxy *proxy, const gchar *uuid, const gchar *name)
{
        GDBusProxy *group = find_group (proxy, uuid, NULL);
        gchar *group_name = dup_lvm_string (group, "Name");
        gboolean ret = group != NULL && strcmp (group_name, name) == 0;

        g_free (group_name);
        g_clear_object (&group);
        return ret;
}

static gboolean
is_group_gone (GduUdProxy *proxy, const gchar *uuid, const gchar *unused)
{
        GDBusProxy *group = find_group (proxy, uuid, NULL);
        gboolean ret = group == NULL;

        g_clear_object (&group);
        return ret;
}

/* The path of the device that shows a volume, once it is there and known to be the volume's */
static gchar *
wait_volume_block (GduUdProxy *proxy, const gchar *volume_path)
{
        UDisksObject *object = get_object (proxy, volume_path);
        GDBusProxy *volume = object != NULL ? get_lvm_iface (object, "LogicalVolume") : NULL;
        gchar *path = dup_lvm_string (volume, "BlockDevice");
        gchar *block_volume;
        GDBusProxy *block = NULL;
        UDisksBlock *typed_block = NULL;

        g_clear_object (&object);
        if (is_set (path))
                object = get_object (proxy, path);
        if (object != NULL) {
                block = get_lvm_iface (object, "Block.LVM2");
                typed_block = udisks_object_get_block (object);
        }
        block_volume = dup_lvm_string (block, "LogicalVolume");
        if (typed_block == NULL || strcmp (block_volume, volume_path) != 0)
                g_clear_pointer (&path, g_free);
        g_free (block_volume);
        g_clear_object (&typed_block);
        g_clear_object (&block);
        g_clear_object (&object);
        g_clear_object (&volume);
        return path;
}

static gchar *
wait_volume_inactive (GduUdProxy *proxy, const gchar *volume_path)
{
        UDisksObject *object = get_object (proxy, volume_path);
        GDBusProxy *volume = object != NULL ? get_lvm_iface (object, "LogicalVolume") : NULL;
        gchar *path = dup_lvm_string (volume, "BlockDevice");
        gboolean ret = volume == NULL || (!get_lvm_boolean (volume, "Active") && !is_set (path));

        g_free (path);
        g_clear_object (&volume);
        g_clear_object (&object);
        return ret ? g_strdup (volume_path) : NULL;
}

/* These become arguments of LVM's programs, so nothing may look like an option.  The rest of what LVM
 * doesn't allow, it says itself.
 */
static gboolean
check_lvm_name (const gchar *name, GError **error)
{
        const gchar *c;
        gboolean ok = name != NULL && *name != '\0' && *name != '-' &&
                      strcmp (name, ".") != 0 && strcmp (name, "..") != 0 && strlen (name) <= 127;

        for (c = name; ok && *c != '\0'; c++)
                ok = g_ascii_isalnum (*c) || strchr ("+_.-", *c) != NULL;
        if (!ok)
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED,
                             _("The name can only contain the letters A to Z, digits and the characters "
                               "+ _ . and -, and can't start with -"));
        return ok;
}

static gboolean
is_name_used (GduUdProxy *proxy, const gchar *name)
{
        GList *objects = get_objects (proxy);
        GList *l;
        gboolean ret = FALSE;

        for (l = objects; l != NULL && !ret; l = l->next) {
                GDBusProxy *group = get_lvm_iface (UDISKS_OBJECT (l->data), "VolumeGroup");
                gchar *group_name = dup_lvm_string (group, "Name");

                ret = group != NULL && strcmp (group_name, name) == 0;
                g_free (group_name);
                g_clear_object (&group);
        }
        g_list_free_full (objects, g_object_unref);
        return ret;
}

static gboolean
check_group_name (GduUdProxy *proxy, const gchar *name, GError **error)
{
        if (!check_lvm_name (name, error))
                return FALSE;
        if (is_name_used (proxy, name)) {
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, _("There already is a volume group with this name"));
                return FALSE;
        }
        return TRUE;
}

/* A volume that isn't active has no device, and so can't be in use */
static gboolean
check_volume_not_in_use (GduUdProxy *proxy, GDBusProxy *volume, GError **error)
{
        gchar *path = dup_lvm_string (volume, "BlockDevice");
        gboolean ret = !is_set (path) || check_not_in_use (proxy, path, error);

        g_free (path);
        return ret;
}

static gboolean
start_volume (GduUdProxy *proxy, GDBusProxy *volume, GError **error)
{
        gchar *path;

        if (!call_lvm (volume, "Activate", g_variant_new ("(@a{sv})", no_options ()), NULL, error))
                return FALSE;
        path = wait_for (proxy, wait_volume_block, g_dbus_proxy_get_object_path (volume));
        if (path == NULL)
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, _("The logical volume did not appear"));
        g_free (path);
        return path != NULL;
}

static gboolean
stop_volume (GduUdProxy *proxy, GDBusProxy *volume, GError **error)
{
        return call_lvm (volume, "Deactivate", g_variant_new ("(@a{sv})", no_options ()), NULL, error) &&
               wait_or_fail (proxy, wait_volume_inactive, g_dbus_proxy_get_object_path (volume), error);
}

static gboolean
lvm_vg_start (Op *op, GError **error)
{
        GDBusProxy *group = find_group (op->proxy, op->str[0], error);
        GList *volumes;
        GList *l;
        gboolean ret = TRUE;

        if (group == NULL)
                return FALSE;
        volumes = get_members (op->proxy, group, "LogicalVolume");
        for (l = volumes; l != NULL && ret; l = l->next) {
                if (!is_volume_pool (l->data) && !get_lvm_boolean (l->data, "Active"))
                        ret = start_volume (op->proxy, l->data, error);
        }
        g_list_free_full (volumes, g_object_unref);
        g_object_unref (group);
        return ret;
}

void
_gdu_ud_pool_lvm_vg_start_async (GduUdProxy *proxy, const char *uuid, GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, lvm_vg_start, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (uuid);
        op_start (op);
}

static gboolean
lvm_vg_stop (Op *op, GError **error)
{
        GDBusProxy *group = find_group (op->proxy, op->str[0], error);
        GList *volumes;
        GList *l;
        gboolean ret = TRUE;

        if (group == NULL)
                return FALSE;
        volumes = get_members (op->proxy, group, "LogicalVolume");
        /* all or nothing */
        for (l = volumes; l != NULL && ret; l = l->next)
                ret = check_volume_not_in_use (op->proxy, l->data, error);
        for (l = volumes; l != NULL && ret; l = l->next) {
                if (!is_volume_pool (l->data) && get_lvm_boolean (l->data, "Active"))
                        ret = stop_volume (op->proxy, l->data, error);
        }
        g_list_free_full (volumes, g_object_unref);
        g_object_unref (group);
        return ret;
}

void
_gdu_ud_pool_lvm_vg_stop_async (GduUdProxy *proxy, const char *uuid, GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, lvm_vg_stop, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (uuid);
        op_start (op);
}

static gboolean
lvm_vg_set_name (Op *op, GError **error)
{
        GDBusProxy *group;
        gboolean ret;

        if (is_group_named (op->proxy, op->str[0], op->str[1]))
                return TRUE;
        if (!check_group_name (op->proxy, op->str[1], error))
                return FALSE;
        group = find_group (op->proxy, op->str[0], error);
        if (group == NULL)
                return FALSE;
        ret = call_lvm (group, "Rename", g_variant_new ("(s@a{sv})", op->str[1], no_options ()), NULL, error) &&
              wait_lvm (op->proxy, is_group_named, op->str[0], op->str[1], error);
        g_object_unref (group);
        return ret;
}

void
_gdu_ud_pool_lvm_vg_set_name_async (GduUdProxy *proxy, const char *uuid, const char *name,
                                    GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, lvm_vg_set_name, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (uuid);
        op->str[1] = g_strdup (name);
        op_start (op);
}

static gboolean
is_in_group (GduUdProxy *proxy, const gchar *path, const gchar *group_path)
{
        UDisksObject *object = get_object (proxy, path);
        GDBusProxy *device = object != NULL ? get_lvm_iface (object, "PhysicalVolume") : NULL;
        gchar *device_group = dup_lvm_string (device, "VolumeGroup");
        /* the application finds the group through the UUID, which appears separately */
        UDisksBlock *block = object != NULL ? udisks_object_get_block (object) : NULL;
        gchar *uuid = block != NULL ? udisks_block_dup_id_uuid (block) : NULL;
        gboolean ret = strcmp (device_group, group_path) == 0 && uuid != NULL && *uuid != '\0';

        g_free (uuid);
        g_clear_object (&block);
        g_free (device_group);
        g_clear_object (&device);
        g_clear_object (&object);
        return ret;
}

/* The daemon needs a moment to load the module */
static gchar *
wait_lvm_manager (GduUdProxy *proxy, const gchar *path)
{
        GDBusProxy *manager = get_iface (proxy, path, "Manager.LVM2", NULL);
        gboolean ret = manager != NULL;

        g_clear_object (&manager);
        return ret ? g_strdup (path) : NULL;
}

static gboolean
lvm_vg_create (Op *op, GError **error)
{
        GDBusProxy *manager;
        gchar *path = NULL;
        gboolean ret = FALSE;
        guint n;

        if (!check_group_name (op->proxy, op->str[0], error))
                return FALSE;
        for (n = 0; op->strv[n] != NULL; n++) {
                if (!check_can_become_member (op->proxy, op->strv[n], error))
                        return FALSE;
        }
        path = wait_for (op->proxy, wait_lvm_manager, "/org/freedesktop/UDisks2/Manager");
        manager = get_iface (op->proxy, path, "Manager.LVM2", NULL);
        g_clear_pointer (&path, g_free);
        if (manager == NULL) {
                g_set_error (error, GDU_ERROR, GDU_ERROR_NOT_SUPPORTED,
                             _("The LVM module of the udisks daemon is not available"));
                return FALSE;
        }
        ret = call_lvm (manager, "VolumeGroupCreate",
                        g_variant_new ("(s^ao@a{sv})", op->str[0], op->strv, no_options ()), &path, error);
        for (n = 0; ret && op->strv[n] != NULL; n++)
                ret = wait_lvm (op->proxy, is_in_group, op->strv[n], path, error);
        g_free (path);
        g_object_unref (manager);
        return ret;
}

void
_gdu_ud_pool_lvm_vg_create_async (GduUdProxy *proxy, const char *name, GPtrArray *devices,
                                  GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, lvm_vg_create, REPLY_VOID, G_CALLBACK (callback), user_data);
        guint n;

        op->str[0] = g_strdup (name);
        op->strv = ptr_array_dup_to_strv (devices);
        for (n = 0; n < devices->len; n++)
                op_add_device (op, devices->pdata[n]);
        op_start (op);
}

/* The daemon doesn't always notice that LVM has erased a device.  This only corrects what is shown, so
 * it must not ask for a password.
 */
static void
rescan (GduUdProxy *proxy, const gchar *path)
{
        UDisksBlock *block = get_iface (proxy, path, "Block", NULL);
        GVariantBuilder options;

        if (block == NULL)
                return;
        g_variant_builder_init (&options, G_VARIANT_TYPE_VARDICT);
        g_variant_builder_add (&options, "{sv}", "auth.no_user_interaction", g_variant_new_boolean (TRUE));
        udisks_block_call_rescan_sync (block, g_variant_builder_end (&options), NULL, NULL);
        g_object_unref (block);
}

static gboolean
lvm_vg_delete (Op *op, GError **error)
{
        GDBusProxy *group = find_group (op->proxy, op->str[0], error);
        GList *volumes;
        GList *devices;
        GList *l;
        gboolean ret;

        if (group == NULL)
                return FALSE;
        /* LVM deletes the volumes too, so notice one that was made a moment ago by another program */
        call_lvm (group, "Poll", NULL, NULL, NULL);
        g_usleep (G_USEC_PER_SEC);
        volumes = get_members (op->proxy, group, "LogicalVolume");
        devices = get_members (op->proxy, group, "PhysicalVolume");
        if (volumes != NULL)
                ret = set_busy (error, _("The volume group still has logical volumes. Delete them first."));
        else
                ret = call_lvm (group, "Delete", g_variant_new ("(b@a{sv})", TRUE, no_options ()), NULL, error) &&
                      wait_lvm (op->proxy, is_group_gone, op->str[0], NULL, error);
        for (l = devices; ret && l != NULL; l = l->next)
                rescan (op->proxy, g_dbus_proxy_get_object_path (l->data));
        g_list_free_full (devices, g_object_unref);
        g_list_free_full (volumes, g_object_unref);
        g_object_unref (group);
        return ret;
}

void
_gdu_ud_pool_lvm_vg_delete_async (GduUdProxy *proxy, const char *uuid, GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, lvm_vg_delete, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (uuid);
        op_start (op);
}

static gboolean
lvm_vg_add_pv (Op *op, GError **error)
{
        GDBusProxy *group = find_group (op->proxy, op->str[0], error);
        gboolean ret;

        if (group == NULL)
                return FALSE;
        ret = check_can_become_member (op->proxy, op->str[1], error) &&
              call_lvm (group, "AddDevice", g_variant_new ("(o@a{sv})", op->str[1], no_options ()), NULL, error) &&
              wait_lvm (op->proxy, is_in_group, op->str[1], g_dbus_proxy_get_object_path (group), error);
        g_object_unref (group);
        return ret;
}

void
_gdu_ud_pool_lvm_vg_add_pv_async (GduUdProxy *proxy, const char *uuid, const char *device,
                                  GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, lvm_vg_add_pv, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (uuid);
        op->str[1] = g_strdup (device);
        op_add_device (op, device);
        op_start (op);
}

static gboolean
is_empty_pv (GduUdProxy *proxy, const gchar *path, const gchar *unused)
{
        UDisksObject *object = get_object (proxy, path);
        GDBusProxy *device = object != NULL ? get_lvm_iface (object, "PhysicalVolume") : NULL;
        gboolean ret = device != NULL && get_lvm_uint64 (device, "FreeSize") == get_lvm_uint64 (device, "Size");

        g_clear_object (&device);
        g_clear_object (&object);
        return ret;
}

static gboolean
remove_pv (GduUdProxy *proxy, GDBusProxy *group, GDBusProxy *device, GError **error)
{
        const gchar *path = g_dbus_proxy_get_object_path (device);
        guint64 size = get_lvm_uint64 (device, "Size");
        guint64 free_size = get_lvm_uint64 (device, "FreeSize");

        if (free_size < size) {
                guint64 group_free_size = get_lvm_uint64 (group, "FreeSize");

                if (group_free_size < free_size || group_free_size - free_size < size - free_size)
                        return set_busy (error, _("The other physical volumes don't have enough free space for "
                                                  "the data on this one"));
                if (!call_lvm (group, "EmptyDevice", g_variant_new ("(o@a{sv})", path, no_options ()), NULL, error) ||
                    !wait_lvm (proxy, is_empty_pv, path, NULL, error))
                        return FALSE;
        }
        if (!call_lvm (group, "RemoveDevice", g_variant_new ("(ob@a{sv})", path, TRUE, no_options ()), NULL, error) ||
            !wait_lvm (proxy, is_in_no_group, path, NULL, error))
                return FALSE;
        rescan (proxy, path);
        return TRUE;
}

static gboolean
lvm_vg_remove_pv (Op *op, GError **error)
{
        GDBusProxy *group = find_group (op->proxy, op->str[0], error);
        GDBusProxy *device = NULL;
        GVariant *missing;
        GList *devices;
        GList *l;
        gboolean ret;

        if (group == NULL)
                return FALSE;
        missing = g_dbus_proxy_get_cached_property (group, "MissingPhysicalVolumes");
        devices = get_members (op->proxy, group, "PhysicalVolume");
        for (l = devices; l != NULL && device == NULL; l = l->next) {
                UDisksBlock *block = get_iface (op->proxy, g_dbus_proxy_get_object_path (l->data), "Block", NULL);
                gchar *uuid = block != NULL ? udisks_block_dup_id_uuid (block) : NULL;

                if (uuid != NULL && g_strcmp0 (uuid, op->str[1]) == 0)
                        device = l->data;
                g_free (uuid);
                g_clear_object (&block);
        }
        if (missing != NULL && g_variant_n_children (missing) > 0)
                /* LVM would delete all volumes that have a part on the missing one */
                ret = set_busy (error, _("A physical volume of the group is missing. Connect it again before "
                                         "you remove one."));
        else if (device == NULL)
                ret = set_busy (error, _("The physical volume is no longer there"));
        else if (devices->next == NULL)
                ret = set_busy (error, _("This is the only physical volume of the group. Delete the volume group "
                                         "instead."));
        else
                ret = remove_pv (op->proxy, group, device, error);
        g_clear_pointer (&missing, g_variant_unref);
        g_list_free_full (devices, g_object_unref);
        g_object_unref (group);
        return ret;
}

void
_gdu_ud_pool_lvm_vg_remove_pv_async (GduUdProxy *proxy, const char *uuid, const char *pv_uuid,
                                     GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, lvm_vg_remove_pv, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (uuid);
        op->str[1] = g_strdup (pv_uuid);
        op_start (op);
}

static gboolean
lvm_lv_start (Op *op, GError **error)
{
        GDBusProxy *volume = find_volume (op->proxy, op->str[0], op->str[1], error);
        gboolean ret = volume != NULL && start_volume (op->proxy, volume, error);

        g_clear_object (&volume);
        return ret;
}

void
_gdu_ud_pool_lvm_lv_start_async (GduUdProxy *proxy, const char *group_uuid, const char *uuid,
                                 GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, lvm_lv_start, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (group_uuid);
        op->str[1] = g_strdup (uuid);
        op_start (op);
}

static gboolean
lvm_lv_stop (Op *op, GError **error)
{
        GDBusProxy *volume = find_volume (op->proxy, op->str[0], op->str[1], error);
        gboolean ret = volume != NULL &&
                       check_volume_not_in_use (op->proxy, volume, error) &&
                       stop_volume (op->proxy, volume, error);

        g_clear_object (&volume);
        return ret;
}

void
_gdu_ud_device_lvm_lv_stop_async (GduUdProxy *proxy, const char *group_uuid, const char *uuid,
                                  GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, lvm_lv_stop, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (group_uuid);
        op->str[1] = g_strdup (uuid);
        op_start (op);
}

/* The path of a volume contains its name, so find it by its UUID again */
static gboolean
lvm_lv_set_name (Op *op, GError **error)
{
        GDBusProxy *volume;
        gint64 deadline;
        gboolean ret;

        if (!check_lvm_name (op->str[2], error))
                return FALSE;
        volume = find_volume (op->proxy, op->str[0], op->str[1], error);
        if (volume == NULL)
                return FALSE;
        ret = call_lvm (volume, "Rename", g_variant_new ("(s@a{sv})", op->str[2], no_options ()), NULL, error);
        g_clear_object (&volume);
        if (!ret)
                return FALSE;

        deadline = g_get_monotonic_time () + WAIT_MAX_USEC;
        do {
                gchar *name;
                gchar *block = NULL;

                volume = find_volume (op->proxy, op->str[0], op->str[1], NULL);
                name = dup_lvm_string (volume, "Name");
                ret = volume != NULL && strcmp (name, op->str[2]) == 0;
                if (ret && get_lvm_boolean (volume, "Active")) {
                        block = wait_volume_block (op->proxy, g_dbus_proxy_get_object_path (volume));
                        ret = block != NULL;
                }
                g_free (block);
                g_free (name);
                g_clear_object (&volume);
                if (!ret)
                        g_usleep (WAIT_STEP_USEC);
        } while (!ret && g_get_monotonic_time () < deadline);
        if (!ret)
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED,
                             _("The volume group does not show the result of the operation"));
        return ret;
}

void
_gdu_ud_pool_lvm_lv_set_name_async (GduUdProxy *proxy, const char *group_uuid, const char *uuid,
                                    const char *name, GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, lvm_lv_set_name, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (group_uuid);
        op->str[1] = g_strdup (uuid);
        op->str[2] = g_strdup (name);
        op_start (op);
}

static gboolean
is_volume_gone (GduUdProxy *proxy, const gchar *group_uuid, const gchar *uuid)
{
        GDBusProxy *volume = find_volume (proxy, group_uuid, uuid, NULL);
        gboolean ret = volume == NULL;

        g_clear_object (&volume);
        return ret;
}

static gboolean
has_snapshots (GduUdProxy *proxy, GDBusProxy *volume)
{
        GList *objects = get_objects (proxy);
        GList *l;
        gboolean ret = FALSE;

        for (l = objects; l != NULL && !ret; l = l->next) {
                GDBusProxy *other = get_lvm_iface (UDISKS_OBJECT (l->data), "LogicalVolume");
                gchar *origin = dup_lvm_string (other, "Origin");

                ret = strcmp (origin, g_dbus_proxy_get_object_path (volume)) == 0;
                g_free (origin);
                g_clear_object (&other);
        }
        g_list_free_full (objects, g_object_unref);
        return ret;
}

static gboolean
lvm_lv_remove (Op *op, GError **error)
{
        GDBusProxy *volume = find_volume (op->proxy, op->str[0], op->str[1], error);
        gboolean ret;

        if (volume == NULL)
                return FALSE;
        if (has_snapshots (op->proxy, volume))
                /* LVM would delete them too */
                ret = set_busy (error, _("There are snapshots of the logical volume. Delete them first."));
        else
                ret = check_volume_not_in_use (op->proxy, volume, error) &&
                      call_lvm (volume, "Delete", g_variant_new ("(@a{sv})", no_options ()), NULL, error) &&
                      wait_lvm (op->proxy, is_volume_gone, op->str[0], op->str[1], error);
        g_object_unref (volume);
        return ret;
}

void
_gdu_ud_pool_lvm_lv_remove_async (GduUdProxy *proxy, const char *group_uuid, const char *uuid,
                                  GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, lvm_lv_remove, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (group_uuid);
        op->str[1] = g_strdup (uuid);
        op_start (op);
}

static gboolean
lvm_lv_create (Op *op, GError **error)
{
        GDBusProxy *group;
        const gchar *fstype = op->str[2];
        gchar *volume_path = NULL;
        gchar *path = NULL;
        guint64 extent_size;
        guint64 free_size;
        guint64 size = op->num[0];
        gboolean ret = FALSE;

        if (!check_lvm_name (op->str[1], error))
                return FALSE;
        group = find_group (op->proxy, op->str[0], error);
        if (group == NULL)
                return FALSE;

        /* LVM only makes volumes of whole extents */
        extent_size = get_lvm_uint64 (group, "ExtentSize");
        free_size = get_lvm_uint64 (group, "FreeSize");
        if (extent_size > 0)
                size = MIN (size / extent_size + (size % extent_size != 0), free_size / extent_size) * extent_size;
        if (size == 0) {
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, _("There is no free space in the volume group"));
                goto out;
        }

        if (!call_lvm (group, "CreatePlainVolume",
                       g_variant_new ("(st@a{sv})", op->str[1], size, no_options ()), &volume_path, error))
                goto out;
        path = wait_for (op->proxy, wait_volume_block, volume_path);
        if (path == NULL) {
                g_set_error (error, GDU_ERROR, GDU_ERROR_FAILED, _("The logical volume did not appear"));
                goto out;
        }
        if (fstype != NULL && *fstype != '\0') {
                if (!format (op->proxy, path, fstype, op->fsoptions, FALSE, error))
                        goto out;
                if (get_option (op->fsoptions, "luks_encrypt") != NULL)
                        op->out_string = wait_for (op->proxy, wait_cleartext, path);
        }
        if (op->out_string == NULL)
                op->out_string = g_steal_pointer (&path);
        ret = TRUE;
 out:
        g_free (path);
        g_free (volume_path);
        g_object_unref (group);
        return ret;
}

void
_gdu_ud_pool_lvm_lv_create_async (GduUdProxy *proxy, const char *group_uuid, const char *name, guint64 size,
                                  const char *fstype, const char **fsoptions,
                                  GduUdStringReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, lvm_lv_create, REPLY_STRING, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (group_uuid);
        op->str[1] = g_strdup (name);
        op->str[2] = g_strdup (fstype);
        op->num[0] = size;
        op->fsoptions = g_strdupv ((gchar **) fsoptions);
        op_start (op);
}
/* ---------------------------------------------------------------------------------------------------- */

static gboolean
not_supported (Op *op, GError **error)
{
        g_set_error_literal (error, GDU_ERROR, GDU_ERROR_NOT_SUPPORTED, op->str[0]);
        return FALSE;
}

void
_gdu_ud_not_supported_async (GduUdProxy *proxy, const char *message, GduUdReply callback, gpointer user_data)
{
        Op *op = op_new (proxy, not_supported, REPLY_VOID, G_CALLBACK (callback), user_data);

        op->str[0] = g_strdup (message);
        op_start (op);
}
