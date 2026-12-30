/* gnome-about-me.c
 * Copyright (C) 2002 Diego Gonzalez
 *
 * Written by: Diego Gonzalez <diego@pemas.net>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2, or (at your option)
 * any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA
 * 02111-1307, USA.
 *
 * OpenSun: GNOME 2.32's About Me without its address card, which needed
 * Evolution Data Server.  It changes the user's picture and password.  The
 * picture is kept in ~/.face, which the screen lock reads, and given to
 * AccountsService, which the login screen asks (it cannot read home
 * directories).
 */

#ifdef HAVE_CONFIG_H
#  include <config.h>
#endif

#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <string.h>
#include <glib/gstdio.h>
#include <gio/gio.h>

#define GNOME_DESKTOP_USE_UNSTABLE_API
#include <libgnomeui/gnome-desktop-thumbnail.h>

#include "gnome-about-me-password.h"

#include "capplet-util.h"

/* The saved picture, and the one on the button, in pixels */
#define FACE_SIZE    150
#define BUTTON_SIZE  72

#define ACCOUNTS_NAME "org.freedesktop.Accounts"

typedef struct {
	GtkBuilder	*dialog;
	GtkWidget	*image;
	GnomeDesktopThumbnailFactory *thumbs;
	gchar		*face;		/* ~/.face */
} GnomeAboutMe;

static void
about_me_error (GnomeAboutMe *me, const gchar *primary, const gchar *secondary)
{
	GtkBuilder *dialog = me->dialog;
	GtkWidget *message;

	message = gtk_message_dialog_new (GTK_WINDOW (WID ("about-me-dialog")),
					  GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR,
					  GTK_BUTTONS_OK, "%s", primary);
	gtk_message_dialog_format_secondary_text (GTK_MESSAGE_DIALOG (message),
						  "%s", secondary);
	gtk_dialog_run (GTK_DIALOG (message));
	gtk_widget_destroy (message);
}

/*** AccountsService ***/

/* The user's object there, or NULL */
static GDBusProxy *
accounts_get_user (GError **error)
{
	GDBusConnection *bus;
	GVariant *reply;
	GDBusProxy *user = NULL;
	const gchar *path;

	bus = g_bus_get_sync (G_BUS_TYPE_SYSTEM, NULL, error);
	if (bus == NULL)
		return NULL;

	reply = g_dbus_connection_call_sync (bus, ACCOUNTS_NAME,
					     "/org/freedesktop/Accounts",
					     ACCOUNTS_NAME, "FindUserById",
					     g_variant_new ("(x)", (gint64) getuid ()),
					     G_VARIANT_TYPE ("(o)"),
					     G_DBUS_CALL_FLAGS_NONE, -1, NULL, error);
	if (reply != NULL) {
		g_variant_get (reply, "(&o)", &path);
		user = g_dbus_proxy_new_sync (bus, G_DBUS_PROXY_FLAGS_NONE, NULL,
					      ACCOUNTS_NAME, path,
					      ACCOUNTS_NAME ".User", NULL, error);
		g_variant_unref (reply);
	}
	g_object_unref (bus);

	return user;
}

static gchar *
accounts_get_picture (void)
{
	GDBusProxy *user;
	GVariant *value;
	gchar *file = NULL;

	user = accounts_get_user (NULL);
	if (user == NULL)
		return NULL;

	value = g_dbus_proxy_get_cached_property (user, "IconFile");
	if (value != NULL) {
		if (g_variant_is_of_type (value, G_VARIANT_TYPE_STRING))
			file = g_variant_dup_string (value, NULL);
		g_variant_unref (value);
	}
	g_object_unref (user);

	return file;
}

/* An empty file name takes the picture away */
static gboolean
accounts_set_picture (const gchar *file, GError **error)
{
	GDBusProxy *user;
	GVariant *reply;

	user = accounts_get_user (error);
	if (user == NULL)
		return FALSE;

	reply = g_dbus_proxy_call_sync (user, "SetIconFile",
					g_variant_new ("(s)", file),
					G_DBUS_CALL_FLAGS_NONE, -1, NULL, error);
	g_object_unref (user);
	if (reply == NULL)
		return FALSE;
	g_variant_unref (reply);

	return TRUE;
}

/*** The picture ***/

static void
about_me_show_picture (GnomeAboutMe *me)
{
	GdkPixbuf *pixbuf;

	pixbuf = gdk_pixbuf_new_from_file_at_size (me->face, BUTTON_SIZE, BUTTON_SIZE, NULL);
	if (pixbuf == NULL) {
		gchar *file = accounts_get_picture ();

		if (file != NULL && *file != '\0')
			pixbuf = gdk_pixbuf_new_from_file_at_size (file, BUTTON_SIZE, BUTTON_SIZE, NULL);
		g_free (file);
	}

	if (pixbuf != NULL) {
		gtk_image_set_from_pixbuf (GTK_IMAGE (me->image), pixbuf);
		g_object_unref (pixbuf);
	} else {
		GtkIconTheme *theme = gtk_icon_theme_get_default ();
		const gchar *name = "stock_person";

		if (!gtk_icon_theme_has_icon (theme, name))
			name = gtk_icon_theme_has_icon (theme, "avatar-default") ?
				"avatar-default" : "user-info";
		gtk_image_set_from_icon_name (GTK_IMAGE (me->image), name, GTK_ICON_SIZE_DIALOG);
		gtk_image_set_pixel_size (GTK_IMAGE (me->image), BUTTON_SIZE);
	}
}

/* The middle square of the picture, the right way up and no larger than
 * needed: the login screen stretches pictures that are not square. */
static GdkPixbuf *
about_me_load_square (GFile *file, GError **error)
{
	GFileInputStream *stream;
	GdkPixbuf *pixbuf, *turned, *square, *scaled;
	int width, height, size;

	stream = g_file_read (file, NULL, error);
	if (stream == NULL)
		return NULL;
	pixbuf = gdk_pixbuf_new_from_stream (G_INPUT_STREAM (stream), NULL, error);
	g_object_unref (stream);
	if (pixbuf == NULL)
		return NULL;

	turned = gdk_pixbuf_apply_embedded_orientation (pixbuf);
	g_object_unref (pixbuf);

	width = gdk_pixbuf_get_width (turned);
	height = gdk_pixbuf_get_height (turned);
	size = MIN (width, height);
	square = gdk_pixbuf_new_subpixbuf (turned, (width - size) / 2,
					   (height - size) / 2, size, size);
	g_object_unref (turned);

	if (size <= FACE_SIZE)
		return square;

	scaled = gdk_pixbuf_scale_simple (square, FACE_SIZE, FACE_SIZE, GDK_INTERP_HYPER);
	g_object_unref (square);

	return scaled;
}

static void
about_me_tell_accounts (GnomeAboutMe *me, const gchar *file)
{
	GError *error = NULL;

	if (accounts_set_picture (file, &error))
		return;

	/* Without AccountsService the picture is still the user's */
	if (g_error_matches (error, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN) ||
	    g_error_matches (error, G_DBUS_ERROR, G_DBUS_ERROR_NAME_HAS_NO_OWNER)) {
		g_message ("AccountsService is not installed: %s", error->message);
	} else {
		g_dbus_error_strip_remote_error (error);
		about_me_error (me, _("The login screen's picture could not be changed"),
				error->message);
	}
	g_error_free (error);
}

static void
about_me_set_picture (GnomeAboutMe *me, GFile *file)
{
	GdkPixbuf *pixbuf;
	gchar *data = NULL;
	gsize length;
	GError *error = NULL;
	gboolean saved;

	pixbuf = about_me_load_square (file, &error);
	saved = pixbuf != NULL &&
		gdk_pixbuf_save_to_buffer (pixbuf, &data, &length, "png", &error, NULL) &&
		g_file_set_contents (me->face, data, length, &error);
	g_free (data);
	if (pixbuf != NULL)
		g_object_unref (pixbuf);

	if (!saved) {
		about_me_error (me, _("The picture could not be changed"), error->message);
		g_error_free (error);
		return;
	}

	g_chmod (me->face, 0644);
	about_me_tell_accounts (me, me->face);
	about_me_show_picture (me);
}

static void
about_me_remove_picture (GnomeAboutMe *me)
{
	if (g_unlink (me->face) != 0 && errno != ENOENT) {
		about_me_error (me, _("The picture could not be changed"), g_strerror (errno));
		return;
	}
	about_me_tell_accounts (me, "");
	about_me_show_picture (me);
}

static void
about_me_update_preview (GtkFileChooser *chooser, GnomeAboutMe *me)
{
	GtkWidget *image;
	GdkPixbuf *pixbuf = NULL;
	gchar *uri;

	uri = gtk_file_chooser_get_preview_uri (chooser);

	if (uri) {
		GFile *file;
		GFileInfo *file_info;

		if (!me->thumbs)
			me->thumbs = gnome_desktop_thumbnail_factory_new (GNOME_DESKTOP_THUMBNAIL_SIZE_NORMAL);

		file = g_file_new_for_uri (uri);
		file_info = g_file_query_info (file,
					       G_FILE_ATTRIBUTE_STANDARD_CONTENT_TYPE,
					       G_FILE_QUERY_INFO_NONE,
					       NULL, NULL);
		g_object_unref (file);

		if (file_info != NULL) {
			const gchar *content_type;

			content_type = g_file_info_get_content_type (file_info);
			if (content_type) {
				gchar *mime_type;

				mime_type = g_content_type_get_mime_type (content_type);
				pixbuf = gnome_desktop_thumbnail_factory_generate_thumbnail (me->thumbs,
											     uri,
											     mime_type);
				g_free (mime_type);
			}
			g_object_unref (file_info);
		}
		g_free (uri);
	}

	image = gtk_file_chooser_get_preview_widget (chooser);
	if (pixbuf != NULL) {
		gtk_image_set_from_pixbuf (GTK_IMAGE (image), pixbuf);
		g_object_unref (pixbuf);
	} else {
		gtk_image_clear (GTK_IMAGE (image));
	}
	gtk_file_chooser_set_preview_widget_active (chooser, TRUE);
}

static void
about_me_image_clicked_cb (GtkWidget *button, GnomeAboutMe *me)
{
	GtkBuilder *dialog = me->dialog;
	GtkFileChooser *chooser;
	GtkFileFilter *filter;
	GtkWidget *image;
	const gchar *faces_dir = DATADIR "/pixmaps/faces";
	const gchar *pics_dir;
	GFile *file = NULL;
	gint response;

	chooser = GTK_FILE_CHOOSER (
		  gtk_file_chooser_dialog_new (_("Select Image"), GTK_WINDOW (WID ("about-me-dialog")),
					       GTK_FILE_CHOOSER_ACTION_OPEN,
					       _("No Image"), GTK_RESPONSE_NO,
					       GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
					       GTK_STOCK_OPEN, GTK_RESPONSE_ACCEPT,
					       NULL));
	gtk_window_set_modal (GTK_WINDOW (chooser), TRUE);
	gtk_dialog_set_default_response (GTK_DIALOG (chooser), GTK_RESPONSE_ACCEPT);

	pics_dir = g_get_user_special_dir (G_USER_DIRECTORY_PICTURES);
	if (pics_dir == NULL || !g_file_test (pics_dir, G_FILE_TEST_IS_DIR))
		pics_dir = g_get_home_dir ();
	if (g_file_test (faces_dir, G_FILE_TEST_IS_DIR)) {
		gtk_file_chooser_add_shortcut_folder (chooser, faces_dir, NULL);
		gtk_file_chooser_add_shortcut_folder (chooser, pics_dir, NULL);
		gtk_file_chooser_set_current_folder (chooser, faces_dir);
	} else {
		gtk_file_chooser_set_current_folder (chooser, pics_dir);
	}
	gtk_file_chooser_set_use_preview_label (chooser, FALSE);

	image = gtk_image_new ();
	gtk_file_chooser_set_preview_widget (chooser, image);
	gtk_widget_set_size_request (image, 128, -1);
	gtk_widget_show (image);
	g_signal_connect (chooser, "update-preview",
			  G_CALLBACK (about_me_update_preview), me);

	filter = gtk_file_filter_new ();
	gtk_file_filter_set_name (filter, _("Images"));
	gtk_file_filter_add_pixbuf_formats (filter);
	gtk_file_chooser_add_filter (chooser, filter);
	filter = gtk_file_filter_new ();
	gtk_file_filter_set_name (filter, _("All Files"));
	gtk_file_filter_add_pattern (filter, "*");
	gtk_file_chooser_add_filter (chooser, filter);

	response = gtk_dialog_run (GTK_DIALOG (chooser));
	if (response == GTK_RESPONSE_ACCEPT)
		file = gtk_file_chooser_get_file (chooser);
	gtk_widget_destroy (GTK_WIDGET (chooser));

	if (file != NULL) {
		about_me_set_picture (me, file);
		g_object_unref (file);
	} else if (response == GTK_RESPONSE_NO) {
		about_me_remove_picture (me);
	}
}

/* A picture dropped on the button */
static gboolean
about_me_image_drop_cb (GtkWidget *widget, GdkDragContext *context,
			gint x, gint y, guint time, GnomeAboutMe *me)
{
	GdkAtom target = gtk_drag_dest_find_target (widget, context, NULL);

	if (target == GDK_NONE)
		return FALSE;
	gtk_drag_get_data (widget, context, target, time);

	return TRUE;
}

static void
about_me_image_dropped_cb (GtkWidget *widget, GdkDragContext *context,
			   gint x, gint y, GtkSelectionData *selection,
			   guint info, guint time, GnomeAboutMe *me)
{
	gchar **uris = gtk_selection_data_get_uris (selection);
	gboolean dropped = uris != NULL && uris[0] != NULL;

	gtk_drag_finish (context, dropped, FALSE, time);
	if (dropped) {
		GFile *file = g_file_new_for_uri (uris[0]);

		about_me_set_picture (me, file);
		g_object_unref (file);
	}
	g_strfreev (uris);
}

/*** The window ***/

static void
about_me_passwd_clicked_cb (GtkWidget *button, GnomeAboutMe *me)
{
	GtkBuilder *dialog = me->dialog;

	gnome_about_me_password (GTK_WINDOW (WID ("about-me-dialog")));
}

int
main (int argc, char **argv)
{
	GnomeAboutMe *me;
	GtkBuilder *dialog;
	GtkWidget *main_dialog, *button;
	GError *error = NULL;
	const gchar *name;
	gchar *str;

	capplet_init (NULL, &argc, &argv);

	/* passwd can end before it reads what it is sent */
	signal (SIGPIPE, SIG_IGN);

	dialog = gtk_builder_new ();
	if (!gtk_builder_add_from_file (dialog, GNOMECC_UI_DIR "/gnome-about-me-dialog.ui", &error)) {
		g_printerr ("%s\n", error->message);
		return 1;
	}

	me = g_new0 (GnomeAboutMe, 1);
	me->dialog = dialog;
	me->face = g_build_filename (g_get_home_dir (), ".face", NULL);

	main_dialog = WID ("about-me-dialog");
	gtk_window_set_resizable (GTK_WINDOW (main_dialog), FALSE);
	capplet_set_icon (main_dialog, "user-info");

	/* GLib says "Unknown" for an account without a full name */
	name = g_get_real_name ();
	if (name == NULL || *name == '\0' || strcmp (name, "Unknown") == 0)
		name = g_get_user_name ();
	str = g_markup_printf_escaped ("<b><span size=\"xx-large\">%s</span></b>", name);
	gtk_label_set_markup (GTK_LABEL (WID ("fullname")), str);
	g_free (str);
	gtk_label_set_text (GTK_LABEL (WID ("login")), g_get_user_name ());
	str = g_strdup_printf (_("About %s"), name);
	gtk_window_set_title (GTK_WINDOW (main_dialog), str);
	g_free (str);

	button = WID ("button-image");
	me->image = gtk_image_new ();
	gtk_container_add (GTK_CONTAINER (button), me->image);
	about_me_show_picture (me);
	g_signal_connect (button, "clicked", G_CALLBACK (about_me_image_clicked_cb), me);
	gtk_drag_dest_set (button, GTK_DEST_DEFAULT_MOTION | GTK_DEST_DEFAULT_HIGHLIGHT,
			   NULL, 0, GDK_ACTION_COPY);
	gtk_drag_dest_add_uri_targets (button);
	g_signal_connect (button, "drag-drop", G_CALLBACK (about_me_image_drop_cb), me);
	g_signal_connect (button, "drag-data-received",
			  G_CALLBACK (about_me_image_dropped_cb), me);

	g_signal_connect (WID ("password"), "clicked",
			  G_CALLBACK (about_me_passwd_clicked_cb), me);

	g_signal_connect (main_dialog, "response", G_CALLBACK (gtk_main_quit), NULL);
	gtk_widget_show_all (main_dialog);
	gtk_main ();

	return 0;
}
