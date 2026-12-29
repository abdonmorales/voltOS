/* Runs one operation of libgdu, the library behind GNOME 2.32's Disk Utility,
 * the way its windows do.  For tools/test-disks2.sh.
 *
 *   disks2-op list
 *   disks2-op DEVICE OPERATION [ARGUMENT...]
 *
 * If DISKS2_MEANWHILE is set, that shell command runs between finding the
 * device and the operation, like a change while a dialog is open.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <gdu/gdu.h>

static GduPool *pool;
static GMainLoop *loop;
static int status = 1;

static void
done (const char *result, GError *error)
{
        if (error != NULL) {
                fprintf (stderr, "error %d: %s\n", error->code, error->message);
                g_error_free (error);
        } else {
                if (result != NULL)
                        printf ("%s\n", result);
                status = 0;
        }
        g_main_loop_quit (loop);
}

static void
on_void (gpointer source, GError *error, gpointer data)
{
        done (NULL, error);
}

/* The library has updated its devices by the time it calls back, so the new
 * device must be known already. */
static void
on_device (gpointer source, char *object_path, GError *error, gpointer data)
{
        GduDevice *device = NULL;

        if (error == NULL) {
                device = gdu_pool_get_by_object_path (pool, object_path);
                if (device == NULL)
                        error = g_error_new (GDU_ERROR, GDU_ERROR_FAILED, "unknown device %s", object_path);
        }
        done (device != NULL ? gdu_device_get_device_file (device) : NULL, error);
        if (device != NULL)
                g_object_unref (device);
        g_free (object_path);
}

static void
on_mounted (GduDevice *device, char *mount_point, GError *error, gpointer data)
{
        if (error == NULL && !gdu_device_is_mounted (device))
                error = g_error_new (GDU_ERROR, GDU_ERROR_FAILED, "device is not mounted afterwards");
        done (mount_point, error);
        g_free (mount_point);
}

static void
on_checked (GduDevice *device, gboolean is_clean, GError *error, gpointer data)
{
        if (error == NULL && !is_clean)
                error = g_error_new (GDU_ERROR, GDU_ERROR_FAILED, "file system is not clean");
        done (NULL, error);
}

static void
on_md_checked (GduDevice *device, guint num_errors, GError *error, gpointer data)
{
        if (error == NULL && num_errors > 0)
                error = g_error_new (GDU_ERROR, GDU_ERROR_FAILED, "%u errors", num_errors);
        done (NULL, error);
}

static void
on_open_files (GduDevice *device, GList *processes, GError *error, gpointer data)
{
        GList *l;

        for (l = processes; l != NULL; l = l->next)
                printf ("%d %s\n", (int) gdu_process_get_id (l->data), gdu_process_get_command_line (l->data));
        g_list_free_full (processes, g_object_unref);
        done (NULL, error);
}

static void
on_benchmark (GduDevice *device, GPtrArray *reads, GPtrArray *writes, GPtrArray *seeks, GError *error, gpointer data)
{
        if (error == NULL) {
                printf ("%u reads, %u writes, %u seeks\n", reads->len, writes->len, seeks->len);
                g_ptr_array_unref (reads);
                g_ptr_array_unref (writes);
                g_ptr_array_unref (seeks);
        }
        done (NULL, error);
}

static void
print_presentables (GduPresentable *parent, int depth)
{
        GList *children, *l;

        children = gdu_pool_get_enclosed_presentables (pool, parent);
        for (l = children; l != NULL; l = l->next) {
                gchar *name = gdu_presentable_get_name (l->data);
                gchar *description = gdu_presentable_get_description (l->data);
                GduDevice *device = gdu_presentable_get_device (l->data);

                printf ("%*s%s [%s] %s %" G_GUINT64_FORMAT "\n", depth * 2, "", name, description,
                        device != NULL ? gdu_device_get_device_file (device) : "-",
                        gdu_presentable_get_size (l->data));
                if (device != NULL)
                        g_object_unref (device);
                g_free (name);
                g_free (description);
                print_presentables (l->data, depth + 1);
        }
        g_list_free_full (children, g_object_unref);
}

static GPtrArray *
object_paths (char **files)
{
        GPtrArray *ret = g_ptr_array_new_with_free_func (g_free);

        for (; *files != NULL; files++) {
                GduDevice *device = gdu_pool_get_by_device_file (pool, *files);

                if (device == NULL) {
                        fprintf (stderr, "no device %s\n", *files);
                        exit (1);
                }
                g_ptr_array_add (ret, g_strdup (gdu_device_get_object_path (device)));
                g_object_unref (device);
        }
        return ret;
}

/* Whether to look at the group again: the daemon can still be reading it */
static gboolean
on_tick (gpointer data)
{
        g_main_loop_quit (loop);
        return G_SOURCE_REMOVE;
}

/* The UUID of the group that a device belongs to.  It can take a moment until it is known. */
static const char *
group_uuid (GduDevice *device)
{
        int i;

        for (i = 0; i < 100 && !gdu_device_is_linux_lvm2_pv (device); i++) {
                g_timeout_add (100, on_tick, NULL);
                g_main_loop_run (loop);
        }
        if (!gdu_device_is_linux_lvm2_pv (device)) {
                fprintf (stderr, "not a physical volume of a group: %s\n", gdu_device_get_device_file (device));
                exit (1);
        }
        return gdu_device_linux_lvm2_pv_get_group_uuid (device);
}

/* The UUID of a volume of the group */
static char *
volume_uuid (GduDevice *device, const char *name)
{
        char **volumes, *start = g_strdup_printf ("name=%s;uuid=", name);
        int i;

        group_uuid (device);
        volumes = gdu_device_linux_lvm2_pv_get_group_logical_volumes (device);
        for (i = 0; volumes[i] != NULL; i++) {
                if (g_str_has_prefix (volumes[i], start)) {
                        char *uuid = g_strdup (volumes[i] + strlen (start));

                        *strchr (uuid, ';') = '\0';
                        g_free (start);
                        return uuid;
                }
        }
        fprintf (stderr, "no volume %s\n", name);
        exit (1);
}

static GduDevice *
volume_device (const char *uuid)
{
        GList *devices = gdu_pool_get_devices (pool), *l;
        GduDevice *ret = NULL;

        for (l = devices; l != NULL && ret == NULL; l = l->next) {
                if (gdu_device_is_linux_lvm2_lv (l->data) &&
                    g_strcmp0 (gdu_device_linux_lvm2_lv_get_uuid (l->data), uuid) == 0)
                        ret = g_object_ref (l->data);
        }
        g_list_free_full (devices, g_object_unref);
        if (ret == NULL) {
                fprintf (stderr, "volume has no device\n");
                exit (1);
        }
        return ret;
}

static gboolean
on_meanwhile_settled (gpointer data)
{
        g_main_loop_quit (loop);
        return G_SOURCE_REMOVE;
}

static void
on_meanwhile_exited (GPid pid, gint wait_status, gpointer data)
{
        g_spawn_close_pid (pid);
        /* the changes arrive a little later */
        g_timeout_add_seconds (2, on_meanwhile_settled, NULL);
}

static gboolean
run_meanwhile (const char *command)
{
        char *command_argv[] = { "sh", "-c", (char *) command, NULL };
        char **environment = g_environ_unsetenv (g_get_environ (), "DISKS2_MEANWHILE");
        GError *error = NULL;
        GPid pid;
        gboolean ret;

        ret = g_spawn_async (NULL, command_argv, environment,
                             G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD, NULL, NULL, &pid, &error);
        g_strfreev (environment);
        if (!ret) {
                fprintf (stderr, "%s\n", error->message);
                g_error_free (error);
                return FALSE;
        }
        g_child_watch_add (pid, on_meanwhile_exited, NULL);
        g_main_loop_run (loop);
        return TRUE;
}

int
main (int argc, char **argv)
{
        GduDevice *device;
        const char *op;
        char **args;
        char *none[] = { NULL };
        int n;

        pool = gdu_pool_new ();
        if (pool == NULL)
                return 1;
        loop = g_main_loop_new (NULL, FALSE);

        if (argc == 2 && strcmp (argv[1], "list") == 0) {
                GList *presentables, *l;

                presentables = gdu_pool_get_presentables (pool);
                for (l = presentables; l != NULL; l = l->next) {
                        GduPresentable *parent = gdu_presentable_get_enclosing_presentable (l->data);

                        if (parent == NULL)
                                print_presentables (l->data, 0);
                        else
                                g_object_unref (parent);
                }
                g_list_free_full (presentables, g_object_unref);
                g_object_unref (pool);
                return 0;
        }
        if (argc < 3)
                return 2;

        device = gdu_pool_get_by_device_file (pool, argv[1]);
        if (device == NULL) {
                fprintf (stderr, "no device %s\n", argv[1]);
                return 1;
        }
        if (g_getenv ("DISKS2_MEANWHILE") != NULL && !run_meanwhile (g_getenv ("DISKS2_MEANWHILE")))
                return 1;
        op = argv[2];
        args = argv + 3;
        n = argc - 3;

        if (g_str_equal (op, "table") && n == 1)
                gdu_device_op_partition_table_create (device, args[0], (gpointer) on_void, NULL);
        else if (g_str_equal (op, "partition") && (n == 6 || n == 7))   /* offset size type name fs label [passphrase] */
                gdu_device_op_partition_create (device, g_ascii_strtoull (args[0], NULL, 10),
                                                g_ascii_strtoull (args[1], NULL, 10),
                                                args[2], args[3], none, args[4], args[5], args[6], TRUE,
                                                (gpointer) on_device, NULL);
        else if (g_str_equal (op, "modify") && n >= 2)                  /* type name flag... */
                gdu_device_op_partition_modify (device, args[0], args[1], args + 2, (gpointer) on_void, NULL);
        else if (g_str_equal (op, "delete") && n == 0)
                gdu_device_op_partition_delete (device, (gpointer) on_void, NULL);
        else if (g_str_equal (op, "format") && (n == 2 || n == 3))      /* fs label [passphrase] */
                gdu_device_op_filesystem_create (device, args[0], args[1], args[2], TRUE, (gpointer) on_void, NULL);
        else if (g_str_equal (op, "label") && n == 1)
                gdu_device_op_filesystem_set_label (device, args[0], (gpointer) on_void, NULL);
        else if (g_str_equal (op, "check") && n == 0)
                gdu_device_op_filesystem_check (device, on_checked, NULL);
        else if (g_str_equal (op, "mount") && n == 0)
                gdu_device_op_filesystem_mount (device, none, on_mounted, NULL);
        else if (g_str_equal (op, "unmount") && n == 0)
                gdu_device_op_filesystem_unmount (device, (gpointer) on_void, NULL);
        else if (g_str_equal (op, "open-files") && n == 0)
                gdu_device_filesystem_list_open_files (device, on_open_files, NULL);
        else if (g_str_equal (op, "lock") && n == 0)
                gdu_device_op_luks_lock (device, (gpointer) on_void, NULL);
        else if (g_str_equal (op, "unlock") && n == 1)
                gdu_device_op_luks_unlock (device, args[0], (gpointer) on_device, NULL);
        else if (g_str_equal (op, "passphrase") && n == 2)
                gdu_device_op_luks_change_passphrase (device, args[0], args[1], (gpointer) on_void, NULL);
        else if (g_str_equal (op, "benchmark") && n == 1)               /* 1: also write */
                gdu_device_op_drive_benchmark (device, atoi (args[0]), (const gchar * const *) none,
                                               on_benchmark, NULL);
        else if (g_str_equal (op, "md-create") && n >= 2)               /* level name device... */
                gdu_pool_op_linux_md_create (pool, object_paths (args + 2), args[0], 0, args[1],
                                             (gpointer) on_device, NULL);
        else if (g_str_equal (op, "md-start"))                          /* device... */
                gdu_pool_op_linux_md_start (pool, object_paths (args), (gpointer) on_device, NULL);
        else if (g_str_equal (op, "md-stop") && n == 0)
                gdu_device_op_linux_md_stop (device, (gpointer) on_void, NULL);
        else if (g_str_equal (op, "md-check") && n == 0)
                gdu_device_op_linux_md_check (device, none, on_md_checked, NULL);
        else if (g_str_equal (op, "md-add") && n == 1)
                gdu_device_op_linux_md_add_spare (device, object_paths (args)->pdata[0], (gpointer) on_void, NULL);
        else if (g_str_equal (op, "md-remove") && n == 1)
                gdu_device_op_linux_md_remove_component (device, object_paths (args)->pdata[0],
                                                         (gpointer) on_void, NULL);
        else if (g_str_equal (op, "md-expand"))                         /* device... */
                gdu_device_op_linux_md_expand (device, object_paths (args), (gpointer) on_void, NULL);
        /* LVM: DEVICE is a physical volume of the group */
        else if (g_str_equal (op, "vg-create") && n >= 2)               /* name device... */
                gdu_pool_op_linux_lvm2_vg_create (pool, args[0], object_paths (args + 1), (gpointer) on_void, NULL);
        else if (g_str_equal (op, "vg-delete") && n == 0)
                gdu_pool_op_linux_lvm2_vg_delete (pool, group_uuid (device), (gpointer) on_void, NULL);
        else if (g_str_equal (op, "vg-start") && n == 0)
                gdu_pool_op_linux_lvm2_vg_start (pool, group_uuid (device), (gpointer) on_void, NULL);
        else if (g_str_equal (op, "vg-stop") && n == 0)
                gdu_pool_op_linux_lvm2_vg_stop (pool, group_uuid (device), (gpointer) on_void, NULL);
        else if (g_str_equal (op, "vg-rename") && n == 1)
                gdu_pool_op_linux_lvm2_vg_set_name (pool, group_uuid (device), args[0], (gpointer) on_void, NULL);
        else if (g_str_equal (op, "vg-add") && n == 1)                  /* device */
                gdu_pool_op_linux_lvm2_vg_add_pv (pool, group_uuid (device), object_paths (args)->pdata[0],
                                                  (gpointer) on_void, NULL);
        else if (g_str_equal (op, "vg-remove") && n == 0)               /* removes DEVICE */
                gdu_pool_op_linux_lvm2_vg_remove_pv (pool, group_uuid (device),
                                                     gdu_device_linux_lvm2_pv_get_uuid (device),
                                                     (gpointer) on_void, NULL);
        else if (g_str_equal (op, "lv-create") && (n == 4 || n == 5))   /* name size fs label [passphrase] */
                gdu_pool_op_linux_lvm2_lv_create (pool, group_uuid (device), args[0],
                                                  g_ascii_strtoull (args[1], NULL, 10), 0, 0, 0,
                                                  args[2], args[3], args[4], TRUE, (gpointer) on_device, NULL);
        else if (g_str_equal (op, "lv-start") && n == 1)
                gdu_pool_op_linux_lvm2_lv_start (pool, group_uuid (device), volume_uuid (device, args[0]),
                                                 (gpointer) on_void, NULL);
        else if (g_str_equal (op, "lv-stop") && n == 1)
                gdu_device_op_linux_lvm2_lv_stop (volume_device (volume_uuid (device, args[0])),
                                                  (gpointer) on_void, NULL);
        else if (g_str_equal (op, "lv-rename") && n == 2)               /* old new */
                gdu_pool_op_linux_lvm2_lv_set_name (pool, group_uuid (device), volume_uuid (device, args[0]), args[1],
                                                    (gpointer) on_void, NULL);
        else if (g_str_equal (op, "lv-delete") && n == 1)
                gdu_pool_op_linux_lvm2_lv_remove (pool, group_uuid (device), volume_uuid (device, args[0]),
                                                  (gpointer) on_void, NULL);
        else {
                fprintf (stderr, "bad operation %s\n", op);
                return 2;
        }

        g_main_loop_run (loop);
        g_object_unref (device);
        g_object_unref (pool);
        return status;
}
