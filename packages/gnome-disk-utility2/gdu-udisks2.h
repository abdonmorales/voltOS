/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 8 -*- */
/* gdu-udisks2.h
 *
 * The part of libgdu that talks to udisks 2.
 *
 * libgdu was written for udisks 1, where every block device was one D-Bus
 * object with some 130 properties.  This file and gdu-udisks2.c present the
 * udisks 2 objects (blocks, drives, RAID arrays, jobs) in that old shape so
 * that the rest of the library, and the application, can stay as they are.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public License
 * as published by the Free Software Foundation; either version 2 of
 * the License, or (at your option) any later version.
 */

#ifndef __GDU_UDISKS2_H
#define __GDU_UDISKS2_H

#include <sys/types.h>
#include <gio/gio.h>
#include <udisks/udisks.h>

#include "gdu-types.h"

G_BEGIN_DECLS

typedef struct
{
  char *native_path;

  guint64 device_detection_time;
  guint64 device_media_detection_time;
  gint64 device_major;
  gint64 device_minor;
  char *device_file;
  char *device_file_presentation;
  char **device_file_by_id;
  char **device_file_by_path;
  gboolean device_is_system_internal;
  gboolean device_is_partition;
  gboolean device_is_partition_table;
  gboolean device_is_removable;
  gboolean device_is_media_available;
  gboolean device_is_media_change_detected;
  gboolean device_is_media_change_detection_polling;
  gboolean device_is_media_change_detection_inhibitable;
  gboolean device_is_media_change_detection_inhibited;
  gboolean device_is_read_only;
  gboolean device_is_drive;
  gboolean device_is_optical_disc;
  gboolean device_is_luks;
  gboolean device_is_luks_cleartext;
  gboolean device_is_mounted;
  gboolean device_is_linux_md_component;
  gboolean device_is_linux_md;
  gboolean device_is_linux_lvm2_lv;
  gboolean device_is_linux_lvm2_pv;
  gboolean device_is_linux_dmmp;
  gboolean device_is_linux_dmmp_component;
  gboolean device_is_linux_loop;
  char **device_mount_paths;
  uid_t device_mounted_by_uid;
  gboolean device_presentation_hide;
  gboolean device_presentation_nopolicy;
  char *device_presentation_name;
  char *device_presentation_icon_name;
  guint64 device_size;
  guint64 device_block_size;

  gboolean job_in_progress;
  char *job_id;
  uid_t job_initiated_by_uid;
  gboolean job_is_cancellable;
  double job_percentage;

  char *id_usage;
  char *id_type;
  char *id_version;
  char *id_uuid;
  char *id_label;

  char *partition_slave;
  char *partition_scheme;
  int partition_number;
  char *partition_type;
  char *partition_label;
  char *partition_uuid;
  char **partition_flags;
  guint64 partition_offset;
  guint64 partition_size;
  guint64 partition_alignment_offset;

  char *partition_table_scheme;
  int partition_table_count;

  char *luks_holder;

  char *luks_cleartext_slave;
  uid_t luks_cleartext_unlocked_by_uid;

  char *drive_vendor;
  char *drive_model;
  char *drive_revision;
  char *drive_serial;
  char *drive_wwn;
  char *drive_connection_interface;
  guint64 drive_connection_speed;
  char **drive_media_compatibility;
  char *drive_media;
  gboolean drive_is_media_ejectable;
  gboolean drive_can_detach;
  gboolean drive_can_spindown;
  gboolean drive_is_rotational;
  guint drive_rotation_rate;
  char *drive_write_cache;
  char *drive_adapter;
  char **drive_ports;
  char **drive_similar_devices;

  gboolean optical_disc_is_blank;
  gboolean optical_disc_is_appendable;
  gboolean optical_disc_is_closed;
  guint optical_disc_num_tracks;
  guint optical_disc_num_audio_tracks;
  guint optical_disc_num_sessions;

  gboolean drive_ata_smart_is_available;
  guint64 drive_ata_smart_time_collected;
  gchar *drive_ata_smart_status;
  gboolean drive_ata_smart_is_failing;
  gint64 drive_ata_smart_num_bad_sectors;      /* -1 if unknown */
  guint64 drive_ata_smart_power_on_seconds;    /* 0 if unknown */
  double drive_ata_smart_temperature;          /* in kelvin, 0 if unknown */
  gchar *drive_ata_smart_selftest_status;

  char *linux_md_component_level;
  int linux_md_component_position;
  int linux_md_component_num_raid_devices;
  char *linux_md_component_uuid;
  char *linux_md_component_home_host;
  char *linux_md_component_name;
  char *linux_md_component_version;
  char *linux_md_component_holder;
  char **linux_md_component_state;

  char *linux_md_state;
  char *linux_md_level;
  int linux_md_num_raid_devices;
  char *linux_md_uuid;
  char *linux_md_home_host;
  char *linux_md_name;
  char *linux_md_version;
  char **linux_md_slaves;
  gboolean linux_md_is_degraded;
  char *linux_md_sync_action;
  double linux_md_sync_percentage;
  guint64 linux_md_sync_speed;

  gchar *linux_lvm2_lv_name;
  gchar *linux_lvm2_lv_uuid;
  gchar *linux_lvm2_lv_group_name;
  gchar *linux_lvm2_lv_group_uuid;

  gchar *linux_lvm2_pv_uuid;
  guint  linux_lvm2_pv_num_metadata_areas;
  gchar *linux_lvm2_pv_group_name;
  gchar *linux_lvm2_pv_group_uuid;
  guint64 linux_lvm2_pv_group_size;
  guint64 linux_lvm2_pv_group_unallocated_size;
  guint64 linux_lvm2_pv_group_sequence_number;
  guint64 linux_lvm2_pv_group_extent_size;
  char **linux_lvm2_pv_group_physical_volumes;
  char **linux_lvm2_pv_group_logical_volumes;

  gchar *linux_dmmp_component_holder;

  gchar *linux_dmmp_name;
  gchar **linux_dmmp_slaves;
  gchar *linux_dmmp_parameters;

  gchar *linux_loop_filename;

} DeviceProperties;

/* ---------------------------------------------------------------------------------------------------- */

/* All udisks 2 objects at one point in time, indexed */
typedef struct _GduUdSnapshot GduUdSnapshot;

GduUdSnapshot *_gdu_ud_snapshot_new  (UDisksClient *client);
void           _gdu_ud_snapshot_free (GduUdSnapshot *snapshot);

/* Object paths of the block devices to show; owned by the snapshot */
GPtrArray     *_gdu_ud_snapshot_get_devices (GduUdSnapshot *snapshot);

DeviceProperties *_gdu_ud_device_properties_new   (GduUdSnapshot *snapshot,
                                                   const gchar   *object_path);
void              _gdu_ud_device_properties_free  (DeviceProperties *props);

/* Object paths are used again: when a logical partition is deleted, the next one takes over its path.
 * This differs for such a device, but not when a device is formatted or partitioned.
 */
gchar            *_gdu_ud_snapshot_get_identity   (GduUdSnapshot *snapshot,
                                                   const gchar   *object_path);
/* These ignore the job_* members / compare only the job_* members */
gboolean          _gdu_ud_device_properties_equal (const DeviceProperties *a,
                                                   const DeviceProperties *b);
gboolean          _gdu_ud_device_job_equal        (const DeviceProperties *a,
                                                   const DeviceProperties *b);

/* ---------------------------------------------------------------------------------------------------- */

/* Stands in for a DBusGProxy: one block device, or the daemon if @object_path is NULL */
typedef struct _GduUdProxy GduUdProxy;

GduUdProxy *_gdu_ud_proxy_new  (GduPool      *pool,
                                UDisksClient *client,
                                const gchar  *object_path,
                                const gchar  *identity);
const gchar *_gdu_ud_proxy_get_identity (GduUdProxy *proxy);
/* Makes all operations on it fail */
void         _gdu_ud_proxy_set_gone     (GduUdProxy *proxy);
gboolean     _gdu_ud_proxy_is_gone      (GduUdProxy *proxy);
/* Operations that are still running keep what they need */
void        _gdu_ud_proxy_free (GduUdProxy *proxy);

/* The benchmark runs in this process, so udisks has no job for it */
gboolean    _gdu_ud_proxy_get_local_job (GduUdProxy *proxy,
                                         gdouble    *out_percentage);

/* In all of these the callback owns the error and any other result */
typedef void (*GduUdReply)          (GduUdProxy *proxy, GError *error, gpointer user_data);
typedef void (*GduUdStringReply)    (GduUdProxy *proxy, char *result, GError *error, gpointer user_data);
typedef void (*GduUdBooleanReply)   (GduUdProxy *proxy, gboolean result, GError *error, gpointer user_data);
typedef void (*GduUdUint64Reply)    (GduUdProxy *proxy, guint64 result, GError *error, gpointer user_data);
typedef void (*GduUdProcessesReply) (GduUdProxy *proxy, GPtrArray *processes, GError *error, gpointer user_data);
typedef void (*GduUdBenchmarkReply) (GduUdProxy *proxy,
                                     GPtrArray  *read_transfer_rate_results,
                                     GPtrArray  *write_transfer_rate_results,
                                     GPtrArray  *access_time_results,
                                     GError     *error,
                                     gpointer    user_data);

/* Element of the arrays that listing open files returns */
typedef struct
{
        pid_t  pid;
        uid_t  uid;
        gchar *command_line;
} GduUdProcess;

void _gdu_ud_device_filesystem_create_async (GduUdProxy *proxy, const char *fstype, const char **options,
                                             GduUdReply callback, gpointer user_data);
void _gdu_ud_device_filesystem_mount_async (GduUdProxy *proxy, const char *fstype, const char **options,
                                            GduUdStringReply callback, gpointer user_data);
void _gdu_ud_device_filesystem_unmount_async (GduUdProxy *proxy, const char **options,
                                              GduUdReply callback, gpointer user_data);
void _gdu_ud_device_filesystem_check_async (GduUdProxy *proxy, const char **options,
                                            GduUdBooleanReply callback, gpointer user_data);
void _gdu_ud_device_filesystem_set_label_async (GduUdProxy *proxy, const char *new_label,
                                                GduUdReply callback, gpointer user_data);
void _gdu_ud_device_filesystem_list_open_files_async (GduUdProxy *proxy,
                                                      GduUdProcessesReply callback, gpointer user_data);
gboolean _gdu_ud_device_filesystem_list_open_files (GduUdProxy *proxy, GPtrArray **processes, GError **error);

void _gdu_ud_device_partition_create_async (GduUdProxy *proxy, guint64 offset, guint64 size,
                                            const char *type, const char *label, const char **flags,
                                            const char **options, const char *fstype, const char **fsoptions,
                                            GduUdStringReply callback, gpointer user_data);
void _gdu_ud_device_partition_delete_async (GduUdProxy *proxy, const char **options,
                                            GduUdReply callback, gpointer user_data);
void _gdu_ud_device_partition_modify_async (GduUdProxy *proxy, const char *type, const char *label,
                                            const char **flags,
                                            GduUdReply callback, gpointer user_data);
void _gdu_ud_device_partition_table_create_async (GduUdProxy *proxy, const char *scheme, const char **options,
                                                  GduUdReply callback, gpointer user_data);

void _gdu_ud_device_luks_unlock_async (GduUdProxy *proxy, const char *secret, const char **options,
                                       GduUdStringReply callback, gpointer user_data);
void _gdu_ud_device_luks_lock_async (GduUdProxy *proxy, const char **options,
                                     GduUdReply callback, gpointer user_data);
void _gdu_ud_device_luks_change_passphrase_async (GduUdProxy *proxy, const char *old_secret,
                                                  const char *new_secret,
                                                  GduUdReply callback, gpointer user_data);

void _gdu_ud_device_drive_eject_async (GduUdProxy *proxy, const char **options,
                                       GduUdReply callback, gpointer user_data);
void _gdu_ud_device_drive_detach_async (GduUdProxy *proxy, const char **options,
                                        GduUdReply callback, gpointer user_data);
void _gdu_ud_device_drive_poll_media_async (GduUdProxy *proxy, GduUdReply callback, gpointer user_data);
void _gdu_ud_device_drive_benchmark_async (GduUdProxy *proxy, gboolean do_write_benchmark, const gchar **options,
                                           GduUdBenchmarkReply callback, gpointer user_data);
void _gdu_ud_device_drive_ata_smart_refresh_data_async (GduUdProxy *proxy, const char **options,
                                                        GduUdReply callback, gpointer user_data);
void _gdu_ud_device_drive_ata_smart_initiate_selftest_async (GduUdProxy *proxy, const char *test,
                                                             const gchar **options,
                                                             GduUdReply callback, gpointer user_data);
/* Asks the daemon for what it read last; does not touch the disk */
GVariant *_gdu_ud_device_drive_ata_smart_get_attributes (GduUdProxy *proxy, GError **error);

void _gdu_ud_device_job_cancel_async (GduUdProxy *proxy, GduUdReply callback, gpointer user_data);

void _gdu_ud_device_linux_md_stop_async (GduUdProxy *proxy, const char **options,
                                         GduUdReply callback, gpointer user_data);
void _gdu_ud_device_linux_md_check_async (GduUdProxy *proxy, const char **options,
                                          GduUdUint64Reply callback, gpointer user_data);
void _gdu_ud_device_linux_md_add_spare_async (GduUdProxy *proxy, const char *component, const char **options,
                                              GduUdReply callback, gpointer user_data);
void _gdu_ud_device_linux_md_remove_component_async (GduUdProxy *proxy, const char *component,
                                                     const char **options,
                                                     GduUdReply callback, gpointer user_data);
void _gdu_ud_pool_linux_md_start_async (GduUdProxy *proxy, GPtrArray *components, const char **options,
                                        GduUdStringReply callback, gpointer user_data);
void _gdu_ud_pool_linux_md_create_async (GduUdProxy *proxy, GPtrArray *components, const char *level,
                                         guint64 stripe_size, const char *name, const char **options,
                                         GduUdStringReply callback, gpointer user_data);

void _gdu_ud_device_linux_md_expand_async (GduUdProxy *proxy, GPtrArray *components,
                                           GduUdReply callback, gpointer user_data);
void _gdu_ud_pool_lvm_vg_start_async (GduUdProxy *proxy, const char *uuid, GduUdReply callback, gpointer user_data);
void _gdu_ud_pool_lvm_vg_stop_async (GduUdProxy *proxy, const char *uuid, GduUdReply callback, gpointer user_data);
void _gdu_ud_pool_lvm_vg_set_name_async (GduUdProxy *proxy, const char *uuid, const char *name,
                                    GduUdReply callback, gpointer user_data);
void _gdu_ud_pool_lvm_vg_create_async (GduUdProxy *proxy, const char *name, GPtrArray *devices,
                                  GduUdReply callback, gpointer user_data);
void _gdu_ud_pool_lvm_vg_delete_async (GduUdProxy *proxy, const char *uuid, GduUdReply callback, gpointer user_data);
void _gdu_ud_pool_lvm_vg_add_pv_async (GduUdProxy *proxy, const char *uuid, const char *device,
                                  GduUdReply callback, gpointer user_data);
void _gdu_ud_pool_lvm_vg_remove_pv_async (GduUdProxy *proxy, const char *uuid, const char *pv_uuid,
                                     GduUdReply callback, gpointer user_data);
void _gdu_ud_pool_lvm_lv_start_async (GduUdProxy *proxy, const char *group_uuid, const char *uuid,
                                 GduUdReply callback, gpointer user_data);
void _gdu_ud_device_lvm_lv_stop_async (GduUdProxy *proxy, const char *group_uuid, const char *uuid,
                                  GduUdReply callback, gpointer user_data);
void _gdu_ud_pool_lvm_lv_set_name_async (GduUdProxy *proxy, const char *group_uuid, const char *uuid,
                                    const char *name, GduUdReply callback, gpointer user_data);
void _gdu_ud_pool_lvm_lv_remove_async (GduUdProxy *proxy, const char *group_uuid, const char *uuid,
                                  GduUdReply callback, gpointer user_data);
void _gdu_ud_pool_lvm_lv_create_async (GduUdProxy *proxy, const char *group_uuid, const char *name, guint64 size,
                                  const char *fstype, const char **fsoptions,
                                  GduUdStringReply callback, gpointer user_data);

/* For what udisks 2 can't do: fails with GDU_ERROR_NOT_SUPPORTED, from the main loop */
void _gdu_ud_not_supported_async (GduUdProxy *proxy, const char *message, GduUdReply callback, gpointer user_data);

G_END_DECLS

#endif /* __GDU_UDISKS2_H */
