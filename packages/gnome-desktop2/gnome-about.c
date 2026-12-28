/*
 * gnome-about: the About entry of the GNOME 2 panel's System menu.
 *
 * GNOME 2.32's own gnome-about needs Python 2 and PyGTK, which are gone.
 * This one takes its name and place (the panel looks for
 * gnome-about.desktop) and says what the desktop is: OpenSun, based on
 * GNOME 2.32, and the system it runs on.
 *
 * Copyright (C) 2026 Abdon Morales
 * License: GPL-2.0-or-later
 */

#include <string.h>
#include <gtk/gtk.h>

#define LOGO "/usr/share/pixmaps/gnome-logo-icon-transparent.png"

/* PRETTY_NAME from os-release, or NULL */
static char *
os_name (void)
{
	const char *files[] = { "/etc/os-release", "/usr/lib/os-release" };
	char       *text, *name = NULL;
	char      **lines;
	guint       i, j;

	for (i = 0; i < G_N_ELEMENTS (files) && name == NULL; i++) {
		if (!g_file_get_contents (files[i], &text, NULL, NULL))
			continue;
		lines = g_strsplit (text, "\n", -1);
		for (j = 0; lines[j] != NULL && name == NULL; j++)
			if (g_str_has_prefix (lines[j], "PRETTY_NAME="))
				name = g_shell_unquote (lines[j] + strlen ("PRETTY_NAME="),
							NULL);
		g_strfreev (lines);
		g_free (text);
	}
	if (name != NULL && !g_utf8_validate (name, -1, NULL)) {
		g_free (name);
		name = NULL;
	}
	return name;
}

int
main (int argc, char **argv)
{
	GtkWidget *dialog;
	GdkPixbuf *logo;
	char      *os, *comments;

	gtk_init (&argc, &argv);

	os = os_name ();
	comments = g_strdup_printf ("The OpenSun desktop, based on GNOME 2.32%s%s",
				    os != NULL ? "\nRunning on " : "",
				    os != NULL ? os : "");
	logo = gdk_pixbuf_new_from_file (LOGO, NULL);

	dialog = gtk_about_dialog_new ();
	g_object_set (dialog,
		      "program-name", "OpenSun",
		      "comments", comments,
		      "copyright",
		      "GNOME 2.32 \302\251 1997-2011 The GNOME Project's contributors\n"
		      "OpenSun is not an official GNOME release",
		      "website", "https://abdonmorales.github.io/voltOS/",
		      "website-label", "OpenSun OS website",
		      NULL);
	gtk_window_set_title (GTK_WINDOW (dialog), "About OpenSun");
	if (logo != NULL) {
		gtk_about_dialog_set_logo (GTK_ABOUT_DIALOG (dialog), logo);
		gtk_window_set_icon (GTK_WINDOW (dialog), logo);
	}
	gtk_window_set_position (GTK_WINDOW (dialog), GTK_WIN_POS_CENTER);

	gtk_dialog_run (GTK_DIALOG (dialog));
	return 0;
}
