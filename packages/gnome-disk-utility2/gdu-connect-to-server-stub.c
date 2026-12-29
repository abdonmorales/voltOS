/* -*- Mode: C; c-basic-offset: 8; indent-tabs-mode: nil; tab-width: 8 -*-
 *
 * voltOS: stand-in for Disks 2.32's "Connect to Server" dialog, which needs
 * the GTK 2 build of avahi-ui that Arch no longer ships.  Remote access is
 * disabled at configure time, so nothing opens this dialog.
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "config.h"
#include "gdu-connect-to-server-dialog.h"

G_DEFINE_TYPE (GduConnectToServerDialog, gdu_connect_to_server_dialog, GTK_TYPE_DIALOG)

static void
gdu_connect_to_server_dialog_class_init (GduConnectToServerDialogClass *klass)
{
}

static void
gdu_connect_to_server_dialog_init (GduConnectToServerDialog *dialog)
{
}

GtkWidget *
gdu_connect_to_server_dialog_new (GtkWindow *parent)
{
        return GTK_WIDGET (g_object_new (GDU_TYPE_CONNECT_TO_SERVER_DIALOG,
                                         "transient-for", parent,
                                         NULL));
}

gchar *
gdu_connect_to_server_dialog_get_user_name (GduConnectToServerDialog *dialog)
{
        return g_strdup ("");
}

gchar *
gdu_connect_to_server_dialog_get_address (GduConnectToServerDialog *dialog)
{
        return g_strdup ("");
}
