/*
 * gnome-help2: the help window of the GNOME 2.32 desktop, in GTK 2.
 *
 * GNOME 2's applications open their manuals (Help > Contents, the Help
 * buttons) as ghelp: addresses.  GNOME 2's own viewer, Yelp 2, needs a
 * Mozilla engine that is long gone, and today's Yelp is a GTK 4 program.
 * This one reads the same DocBook manuals, from
 *
 *     HELPDIR/<manual>/<language>/<manual>.xml
 *
 * and draws them with GtkTextView, so it needs no web engine.  A manual is
 * shown a chapter or first-level section at a time, with its table of
 * contents in the side pane.
 *
 *     gnome-help2 [ghelp:manual[?section]]
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <string.h>
#include <stdlib.h>
#include <gtk/gtk.h>
#include <gdk/gdkkeysyms.h>
#include <libxml/parser.h>
#include <libxml/tree.h>

#ifndef HELPDIR
#define HELPDIR "/usr/share/gnome/help"
#endif

#define LINK_COLOR   "#1f4f9f"
#define TITLE_COLOR  "#33506e"
#define STEP         26		/* indentation of a list or a note, in pixels */
#define PAGE_MARGIN  14
#define CELL_PAD     6

/* A manual that has been read. */
typedef struct {
	char *name;
	char *dir;
	char *title;
	xmlDocPtr xml;
	xmlNodePtr root;
	GHashTable *ids;	/* id -> xmlNodePtr */
} Manual;

/* A place in the history. */
typedef struct {
	Manual *manual;		/* NULL: the list of manuals */
	xmlNodePtr page;
	double scroll;
} Place;

/* A cell of a table on the page. */
typedef struct {
	GtkWidget *label;
	int col, span;
} Cell;

typedef struct {
	GtkTextChildAnchor *anchor;
	GArray *cells;		/* Cell */
	int ncols;
	double *weights;
	int margin;
} Table;

typedef struct {
	int offset;		/* in the page's text */
	GtkWidget *label;	/* or in this cell of a table there */
	int start, end;
} Match;

static GtkWidget *window, *view, *tree, *find_bar, *find_entry, *find_status;
static GtkTextBuffer *buffer;
static GtkTreeStore *store;
static GtkActionGroup *actions;
static GdkCursor *hand_cursor;

static GHashTable *manuals;	/* name -> Manual */
static Manual *cur_manual;
static xmlNodePtr cur_page;
static GQueue back_places = G_QUEUE_INIT, forward_places = G_QUEUE_INIT;
static GSList *tables;
static int view_width;
static GArray *matches;
static int match_index = -1;
static gboolean tree_updating;

enum { COL_TITLE, COL_NODE, COL_MANUAL, N_COLS };

static void go_to(Manual *m, xmlNodePtr page, const char *id, gboolean record);
static gboolean open_address(const char *address, gboolean record);

/* ---- XML ------------------------------------------------------------- */

static gboolean
is(xmlNodePtr n, const char *names)
{
	/* names: "a b c" */
	size_t len;
	const char *p;

	if (!n || n->type != XML_ELEMENT_NODE)
		return FALSE;
	len = strlen((const char *)n->name);
	for (p = names; (p = strstr(p, (const char *)n->name)) != NULL; p += len)
		if ((p == names || p[-1] == ' ') && (p[len] == ' ' || p[len] == '\0'))
			return TRUE;
	return FALSE;
}

static xmlNodePtr
child(xmlNodePtr n, const char *names)
{
	xmlNodePtr c;

	for (c = n ? n->children : NULL; c; c = c->next)
		if (is(c, names))
			return c;
	return NULL;
}

static char *
attr(xmlNodePtr n, const char *name)
{
	xmlChar *v = xmlGetProp(n, (const xmlChar *)name);
	char *s = v ? g_strdup((char *)v) : NULL;

	xmlFree(v);
	return s;
}

/* The text of a node on one line. */
static char *
plain_text(xmlNodePtr n)
{
	xmlChar *raw = n ? xmlNodeGetContent(n) : NULL;
	GString *out = g_string_new(NULL);
	const char *p;
	gboolean space = FALSE;

	for (p = raw ? (const char *)raw : ""; *p; p++) {
		if (g_ascii_isspace(*p)) {
			space = out->len > 0;
			continue;
		}
		if (space)
			g_string_append_c(out, ' ');
		space = FALSE;
		g_string_append_c(out, *p);
	}
	xmlFree(raw);
	return g_string_free(out, FALSE);
}

#define INFO "articleinfo bookinfo"
#define CHAPTERS "part chapter appendix preface glossary reference"
#define SECTIONS "sect1 section"
#define ADMONITIONS "note tip caution warning important"

/* Is this node shown as a page of its own? */
static gboolean
is_page(xmlNodePtr n)
{
	if (!n || n->type != XML_ELEMENT_NODE)
		return FALSE;
	if (!n->parent || n->parent->type != XML_ELEMENT_NODE)
		return TRUE;
	if (is(n, INFO) && !n->parent->parent->parent)
		return TRUE;	/* "About": authors, copyright, license */
	if (is(n, CHAPTERS))
		return is(n->parent, "book part article");
	return is(n, SECTIONS) && is(n->parent, "article book part chapter appendix preface");
}

static xmlNodePtr
page_of(xmlNodePtr n)
{
	while (n && !is_page(n))
		n = n->parent;
	return n;
}

/* GTK's own (translated) word for a stock item, without its mnemonic. */
static char *
stock_word(const char *id)
{
	GtkStockItem item;
	GString *s = g_string_new(NULL);
	const char *p, *close;

	if (!gtk_stock_lookup(id, &item))
		return g_string_free(s, FALSE);
	for (p = g_dgettext(item.translation_domain, item.label); *p; p++) {
		if (p[0] == '(' && p[1] == '_' && (close = strchr(p, ')')))
			p = close;	/* the "(_A)" of Chinese, Japanese, Korean */
		else if (*p != '_')
			g_string_append_c(s, *p);
	}
	return g_string_free(s, FALSE);
}

static char *
title_of(xmlNodePtr n)
{
	xmlNodePtr t;

	if (is(n, INFO))
		return stock_word(GTK_STOCK_ABOUT);
	t = child(n, "title");
	if (!t)
		t = child(child(n, "articleinfo bookinfo sectioninfo sect1info chapterinfo"), "title");
	return plain_text(t);
}

static void
collect_ids(xmlNodePtr n, GHashTable *ids)
{
	xmlNodePtr c;
	char *id;

	for (c = n; c; c = c->next) {
		if (c->type != XML_ELEMENT_NODE)
			continue;
		if ((id = attr(c, "id")) != NULL) {
			if (!g_hash_table_lookup(ids, id))
				g_hash_table_insert(ids, id, c);
			else
				g_free(id);
		}
		collect_ids(c->children, ids);
	}
}

/* ---- Manuals ---------------------------------------------------------- */

/* A manual's name comes from an address: a plain file name, no path. */
static gboolean
valid_name(const char *name)
{
	const char *p;

	if (!name || !*name || *name == '.')
		return FALSE;
	for (p = name; *p; p++)
		if (!g_ascii_isalnum(*p) && !strchr("-_.+", *p))
			return FALSE;
	return TRUE;
}

/* The file of a manual in the user's language, or else in English. */
static char *
manual_file(const char *name)
{
	const char * const *lang;
	char *base, *path;

	if (!valid_name(name))
		return NULL;
	base = g_strconcat(name, ".xml", NULL);
	for (lang = g_get_language_names(); *lang; lang++) {
		/* The originals, in "C", are English. */
		path = g_build_filename(HELPDIR, name,
		    strcmp(*lang, "en") == 0 ? "C" : *lang, base, NULL);
		if (g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
			g_free(base);
			return path;
		}
		g_free(path);
	}
	g_free(base);
	return NULL;
}

static Manual *
load_manual(const char *name)
{
	Manual *m = g_hash_table_lookup(manuals, name);
	char *path;
	xmlDocPtr xml;

	if (m || !(path = manual_file(name)))
		return m;
	xml = xmlReadFile(path, NULL, XML_PARSE_NONET | XML_PARSE_NOENT |
	    XML_PARSE_NOCDATA | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
	if (!xml || !xmlDocGetRootElement(xml)) {
		g_warning("cannot read %s", path);
		if (xml)
			xmlFreeDoc(xml);
		g_free(path);
		return NULL;
	}
	m = g_new0(Manual, 1);
	m->name = g_strdup(name);
	m->dir = g_path_get_dirname(path);
	m->xml = xml;
	m->root = xmlDocGetRootElement(xml);
	m->title = title_of(m->root);
	if (!*m->title) {
		g_free(m->title);
		m->title = g_strdup(name);
	}
	m->ids = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	collect_ids(m->root, m->ids);
	g_hash_table_insert(manuals, m->name, m);
	g_free(path);
	return m;
}

/*
 * Split a ghelp: address into the manual's name and the section's id:
 *   ghelp:NAME  ghelp:NAME?ID  ghelp:NAME#ID  ghelp:NAME/FILE.xml?ID
 *   ghelp:///usr/share/gnome/help/NAME/LANG/NAME.xml?ID   (GNOME Terminal)
 */
static gboolean
parse_address(const char *address, char **name, char **id)
{
	const char *p, *end;
	char *path, *slash;
	char **parts;
	guint n;

	*name = *id = NULL;
	if (g_ascii_strncasecmp(address, "ghelp:", 6) == 0)
		address += 6;
	else if (g_ascii_strncasecmp(address, "gnome-help:", 11) == 0)
		address += 11;
	p = address;
	end = p + strcspn(p, "?#");
	if (*end && end[1])
		*id = g_uri_unescape_string(end + 1, NULL);
	path = g_uri_unescape_segment(p, end, NULL);
	if (path && g_str_has_prefix(path, "///")) {
		/* .../NAME/LANG/FILE */
		parts = g_strsplit(path, "/", -1);
		n = g_strv_length(parts);
		if (n >= 3)
			*name = g_strdup(parts[n - 3]);
		g_strfreev(parts);
	} else if (path) {
		for (p = path; *p == '/'; p++)
			;
		*name = g_strdup(p);
		if ((slash = strchr(*name, '/')) != NULL)
			*slash = '\0';
	}
	g_free(path);
	if (valid_name(*name))
		return TRUE;
	g_free(*name);
	g_free(*id);
	*name = *id = NULL;
	return FALSE;
}

/* Can this link be followed?  Others are shown as plain text. */
static gboolean
link_works(const char *href)
{
	char *name, *id, *path;

	if (*href == '#')
		return cur_manual && g_hash_table_lookup(cur_manual->ids, href + 1);
	if (g_ascii_strncasecmp(href, "ghelp:", 6) == 0) {
		if (!parse_address(href, &name, &id))
			return FALSE;
		path = manual_file(name);
		g_free(name);
		g_free(id);
		g_free(path);
		return path != NULL;
	}
	return g_ascii_strncasecmp(href, "http:", 5) == 0 ||
	    g_ascii_strncasecmp(href, "https:", 6) == 0 ||
	    g_ascii_strncasecmp(href, "ftp:", 4) == 0 ||
	    g_ascii_strncasecmp(href, "mailto:", 7) == 0;
}

static void
show_error(const char *primary, const char *secondary)
{
	GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(window),
	    GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
	    GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", primary);

	if (secondary)
		gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d),
		    "%s", secondary);
	gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
}

static void
follow(const char *href)
{
	GError *error = NULL;

	if (*href == '#')
		go_to(cur_manual, NULL, href + 1, TRUE);
	else if (g_ascii_strncasecmp(href, "ghelp:", 6) == 0)
		open_address(href, TRUE);
	else if (!gtk_show_uri(gtk_widget_get_screen(window), href,
	    gtk_get_current_event_time(), &error)) {
		show_error("Could not open the link", error->message);
		g_error_free(error);
	}
}

/* ---- Drawing a page --------------------------------------------------- */

typedef struct {
	GPtrArray *tags;	/* in force for the text being added */
	int margin;
	char *bullet;		/* goes before the next paragraph */
	gboolean open;		/* a paragraph has been started */
	gboolean space;		/* the text so far ends in a space */
	gboolean pre;
	int depth;		/* of sections in the page */
} Draw;

static void draw_children(Draw *d, xmlNodePtr n);
static void draw_node(Draw *d, xmlNodePtr n);

static GtkTextTag *
tag(const char *name)
{
	return gtk_text_tag_table_lookup(gtk_text_buffer_get_tag_table(buffer), name);
}

static void
push(Draw *d, GtkTextTag *t)
{
	g_ptr_array_add(d->tags, t);
}

static void
pop(Draw *d)
{
	g_ptr_array_set_size(d->tags, d->tags->len - 1);
}

/* The indentation of a paragraph; with a bullet, its text hangs. */
static GtkTextTag *
margin_tag(int margin, gboolean hanging)
{
	char *name = g_strdup_printf("margin-%d%s", margin, hanging ? "-h" : "");
	GtkTextTag *t = tag(name);
	PangoTabArray *tabs;

	if (!t) {
		t = gtk_text_buffer_create_tag(buffer, name, "left-margin",
		    PAGE_MARGIN + margin - (hanging ? STEP - 6 : 0), NULL);
		if (hanging) {
			tabs = pango_tab_array_new_with_positions(1, TRUE,
			    PANGO_TAB_LEFT, STEP - 6);
			/* A negative indent moves the other lines right. */
			g_object_set(t, "indent", -(STEP - 6), "tabs", tabs, NULL);
			pango_tab_array_free(tabs);
		}
	}
	g_free(name);
	return t;
}

static void
raw_insert(Draw *d, const char *text, int len)
{
	GtkTextIter start, end;
	int offset;
	guint i;

	gtk_text_buffer_get_end_iter(buffer, &end);
	offset = gtk_text_iter_get_offset(&end);
	gtk_text_buffer_insert(buffer, &end, text, len);
	gtk_text_buffer_get_iter_at_offset(buffer, &start, offset);
	for (i = 0; i < d->tags->len; i++)
		gtk_text_buffer_apply_tag(buffer, d->tags->pdata[i], &start, &end);
}

/* Tag what was added since offset. */
static void
tag_since(int offset, GtkTextTag *t)
{
	GtkTextIter start, end;

	gtk_text_buffer_get_iter_at_offset(buffer, &start, offset);
	gtk_text_buffer_get_end_iter(buffer, &end);
	gtk_text_buffer_apply_tag(buffer, t, &start, &end);
}

static int
end_offset(void)
{
	return gtk_text_buffer_get_char_count(buffer);
}

static void
start_paragraph(Draw *d)
{
	guint tags;

	if (d->open)
		return;
	d->open = TRUE;
	d->space = TRUE;
	/* The paragraph's indentation is the first tag of the stack. */
	d->tags->pdata[0] = margin_tag(d->margin, d->bullet != NULL);
	if (d->bullet) {
		/* Not underlined with a link that begins the paragraph. */
		tags = d->tags->len;
		d->tags->len = 1;
		raw_insert(d, d->bullet, -1);
		raw_insert(d, "\t", 1);
		d->tags->len = tags;
		g_free(d->bullet);
		d->bullet = NULL;
	}
}

static void
end_paragraph(Draw *d)
{
	if (!d->open)
		return;
	raw_insert(d, "\n", 1);
	d->open = FALSE;
}

/* Text of the manual: runs of white space are one space, except in <screen>. */
static void
draw_text(Draw *d, const char *text)
{
	GString *s;
	const char *p;

	if (d->pre) {
		start_paragraph(d);
		raw_insert(d, text, -1);
		return;
	}
	s = g_string_new(NULL);
	for (p = text; *p; p++) {
		if (!g_ascii_isspace(*p)) {
			if (!d->open)
				start_paragraph(d);
			g_string_append_c(s, *p);
			d->space = FALSE;
		} else if (d->open && !d->space) {
			g_string_append_c(s, ' ');
			d->space = TRUE;
		}
	}
	if (s->len)
		raw_insert(d, s->str, s->len);
	g_string_free(s, TRUE);
}

static void
draw_tagged(Draw *d, xmlNodePtr n, const char *name)
{
	push(d, tag(name));
	draw_children(d, n);
	pop(d);
}

static void
draw_link(Draw *d, xmlNodePtr n, const char *href, const char *text)
{
	GtkTextTag *t;

	if (!link_works(href)) {
		if (text)
			draw_text(d, text);
		else
			draw_children(d, n);
		return;
	}
	t = gtk_text_buffer_create_tag(buffer, NULL, "foreground", LINK_COLOR,
	    "underline", PANGO_UNDERLINE_SINGLE, NULL);
	g_object_set_data_full(G_OBJECT(t), "href", g_strdup(href), g_free);
	push(d, t);
	if (text)
		draw_text(d, text);
	else
		draw_children(d, n);
	pop(d);
}

/* The address a link or cross reference leads to, and the text of one
 * without its own. */
static char *
link_target(xmlNodePtr n, char **text)
{
	char *to, *href, *label;
	xmlNodePtr target;

	*text = NULL;
	if (is(n, "ulink")) {
		href = attr(n, "url");
		if (href && !n->children)
			*text = g_strdup(href);
		return href;
	}
	if (!(to = attr(n, "linkend")))
		return NULL;
	if (is(n, "xref") || !n->children) {
		target = cur_manual ? g_hash_table_lookup(cur_manual->ids, to) : NULL;
		label = attr(n, "endterm");
		if (label && cur_manual)
			*text = plain_text(g_hash_table_lookup(cur_manual->ids, label));
		g_free(label);
		if (!*text && target && !(*text = attr(target, "xreflabel")))
			*text = is(target, "glossentry") ?
			    plain_text(child(target, "glossterm")) :
			    is(target, "varlistentry") ?
			    plain_text(child(target, "term")) : title_of(target);
		/* A place in the text: the title of the section it is in. */
		while (target && *text && !**text && target->parent &&
		    target->parent->type == XML_ELEMENT_NODE) {
			target = target->parent;
			g_free(*text);
			*text = title_of(target);
		}
		if (!*text || !**text) {
			g_free(*text);
			*text = g_strdup(to);
		}
	}
	href = g_strconcat("#", to, NULL);
	g_free(to);
	return href;
}

static GdkPixbuf *
load_image(xmlNodePtr imagedata)
{
	char *ref = attr(imagedata, "fileref"), *path;
	GdkPixbuf *pix = NULL, *small;
	int w, h, max = MAX(view_width - 2 * PAGE_MARGIN - STEP, 200);

	if (!ref || !cur_manual)
		goto out;
	path = g_build_filename(cur_manual->dir, ref, NULL);
	if (!g_file_test(path, G_FILE_TEST_EXISTS)) {
		/* Only some translations have pictures of their own. */
		g_free(path);
		path = g_build_filename(cur_manual->dir, "..", "C", ref, NULL);
	}
	pix = gdk_pixbuf_new_from_file(path, NULL);
	g_free(path);
	if (pix && (w = gdk_pixbuf_get_width(pix)) > max) {
		h = MAX(gdk_pixbuf_get_height(pix) * max / w, 1);
		small = gdk_pixbuf_scale_simple(pix, max, h, GDK_INTERP_BILINEAR);
		g_object_unref(pix);
		pix = small;
	}
out:
	g_free(ref);
	return pix;
}

static void
draw_pixbuf(Draw *d, GdkPixbuf *pix)
{
	GtkTextIter end;
	int offset;

	start_paragraph(d);
	offset = end_offset();
	gtk_text_buffer_get_end_iter(buffer, &end);
	gtk_text_buffer_insert_pixbuf(buffer, &end, pix);
	tag_since(offset, d->tags->pdata[0]);
	d->space = FALSE;
}

static void
draw_media(Draw *d, xmlNodePtr n)
{
	xmlNodePtr c, data;
	GdkPixbuf *pix;

	for (c = n->children; c; c = c->next) {
		data = is(c, "imageobject") ? child(c, "imagedata") : NULL;
		if (data && (pix = load_image(data)) != NULL) {
			draw_pixbuf(d, pix);
			g_object_unref(pix);
			return;
		}
	}
	for (c = n->children; c; c = c->next)
		if (is(c, "textobject"))
			draw_children(d, c);
}

/* A sub-element that the elements around it need spelled out. */
static void
draw_joined(Draw *d, xmlNodePtr n, const char *with)
{
	xmlNodePtr c;
	gboolean first = TRUE;

	for (c = n->children; c; c = c->next) {
		if (c->type != XML_ELEMENT_NODE || is(c, "shortcut"))
			continue;
		if (!first)
			draw_text(d, with);
		first = FALSE;
		draw_node(d, c);
	}
	if ((c = child(n, "shortcut")) != NULL) {
		draw_text(d, " (");
		draw_children(d, c);
		draw_text(d, ")");
	}
}

/* ---- Tables: labels in a GtkTable, laid over the text ------------------ */

static const struct { const char *names, *start, *end; } cell_markup[] = {
	{ "guilabel guibutton guimenu guimenuitem guisubmenu guiicon keycap interface",
	    "<b>", "</b>" },
	{ "command filename literal userinput computeroutput option screen "
	    "programlisting varname systemitem prompt", "<tt>", "</tt>" },
	{ "emphasis citetitle firstterm replaceable", "<i>", "</i>" },
};

static void
cell_text(GString *s, xmlNodePtr n)
{
	xmlNodePtr c;
	const char *p, *sep;
	char *href, *text, *esc;
	gboolean first;
	guint i;

	for (c = n->children; c; c = c->next) {
		if (c->type == XML_TEXT_NODE || c->type == XML_CDATA_SECTION_NODE) {
			for (p = (const char *)c->content; *p; p++) {
				if (g_ascii_isspace(*p)) {
					if (s->len && !g_ascii_isspace(s->str[s->len - 1]))
						g_string_append_c(s, ' ');
				} else if (*p == '&')
					g_string_append(s, "&amp;");
				else if (*p == '<')
					g_string_append(s, "&lt;");
				else if (*p == '>')
					g_string_append(s, "&gt;");
				else
					g_string_append_c(s, *p);
			}
			continue;
		}
		if (c->type != XML_ELEMENT_NODE || is(c, "indexterm remark"))
			continue;
		if (is(c, "para simpara listitem term title literallayout") &&
		    s->len && s->str[s->len - 1] != '\n' && !g_str_has_suffix(s->str, "• "))
			g_string_append_c(s, '\n');
		if (is(c, "listitem") && !is(n, "varlistentry"))
			g_string_append(s, "• ");
		if (is(c, "keycombo menuchoice")) {
			sep = is(c, "keycombo") ? "+" : " ▸ ";
			first = TRUE;
			for (n = c->children; n; n = n->next) {
				if (n->type != XML_ELEMENT_NODE)
					continue;
				if (!first)
					g_string_append(s, sep);
				first = FALSE;
				esc = plain_text(n);
				text = g_markup_printf_escaped("<b>%s</b>", esc);
				g_string_append(s, text);
				g_free(esc);
				g_free(text);
			}
			n = c->parent;
			continue;
		}
		if (is(c, "link xref ulink")) {
			href = link_target(c, &text);
			if (!text)
				text = plain_text(c);
			esc = href && link_works(href) ?
			    g_markup_printf_escaped("<a href=\"%s\">%s</a>", href, text) :
			    g_markup_escape_text(text, -1);
			g_string_append(s, esc);
			g_free(esc);
			g_free(text);
			g_free(href);
			continue;
		}
		if (is(c, "imageobject"))
			continue;
		for (i = 0; i < G_N_ELEMENTS(cell_markup); i++)
			if (is(c, cell_markup[i].names))
				break;
		if (i < G_N_ELEMENTS(cell_markup))
			g_string_append(s, cell_markup[i].start);
		cell_text(s, c);
		if (i < G_N_ELEMENTS(cell_markup))
			g_string_append(s, cell_markup[i].end);
	}
}

/* Following a link draws a new page, which destroys the label it is in:
 * do it after GtkLabel has finished with the click. */
static gboolean
follow_later(gpointer href)
{
	follow(href);
	g_free(href);
	return FALSE;
}

static gboolean
on_cell_link(GtkLabel *label, const char *uri, gpointer data)
{
	(void)label; (void)data;
	g_idle_add(follow_later, g_strdup(uri));
	return TRUE;
}

static void
size_table(Table *t)
{
	int avail = view_width - 2 * PAGE_MARGIN - t->margin - (t->ncols + 1);
	double total = 0, share;
	guint i;
	int c;

	for (c = 0; c < t->ncols; c++)
		total += t->weights[c];
	for (i = 0; i < t->cells->len; i++) {
		Cell *cell = &g_array_index(t->cells, Cell, i);

		share = 0;
		for (c = cell->col; c < cell->col + cell->span; c++)
			share += t->weights[c];
		gtk_widget_set_size_request(cell->label,
		    MAX((int)(avail * share / total) + cell->span - 1 - 2 * CELL_PAD, 30), -1);
	}
}

/* The column a colspec's name stands for, or -1. */
static int
named_column(xmlNodePtr tgroup, const char *name)
{
	xmlNodePtr c;
	char *s;
	int col = 0, found = -1;

	for (c = tgroup->children; c && name; c = c->next) {
		if (!is(c, "colspec"))
			continue;
		if ((s = attr(c, "colnum")) != NULL)
			col = atoi(s) - 1;
		g_free(s);
		s = attr(c, "colname");
		if (s && strcmp(s, name) == 0)
			found = col;
		g_free(s);
		col++;
	}
	return found;
}

/* Mark where a node with an id is on the page, for links to it. */
static void
mark_id(xmlNodePtr n)
{
	char *id = attr(n, "id"), *name;
	GtkTextIter end;

	if (!id)
		return;
	name = g_strconcat("id:", id, NULL);
	gtk_text_buffer_get_end_iter(buffer, &end);
	if (!gtk_text_buffer_get_mark(buffer, name))
		gtk_text_buffer_create_mark(buffer, name, &end, TRUE);
	g_free(name);
	g_free(id);
}

/* What is in a table is marked where the table is. */
static void
mark_ids_in(xmlNodePtr n)
{
	xmlNodePtr c;

	for (c = n->children; c; c = c->next)
		if (c->type == XML_ELEMENT_NODE) {
			mark_id(c);
			mark_ids_in(c);
		}
}

static void
draw_tgroup(Draw *d, xmlNodePtr tgroup)
{
	static const GdkColor line = { 0, 0xb4b4, 0xbcbc, 0xc4c4 };
	static const GdkColor head = { 0, 0xe2e2, 0xe9e9, 0xf0f0 };
	xmlNodePtr part, row, e, spec;
	GtkWidget *grid, *frame, *box, *pad;
	GtkTextIter end;
	GArray *busy;		/* rows each column is still taken for */
	Table *t;
	char *s, *s2;
	int cols, col, r = 0, i, offset;

	s = attr(tgroup, "cols");
	cols = s ? atoi(s) : 0;
	g_free(s);
	if (cols < 1 || cols > 64)
		return;

	t = g_new0(Table, 1);
	t->ncols = cols;
	t->margin = d->margin;
	t->cells = g_array_new(FALSE, FALSE, sizeof(Cell));
	t->weights = g_new(double, cols);
	for (i = 0; i < cols; i++)
		t->weights[i] = 1;
	for (i = 0, spec = tgroup->children; spec; spec = spec->next) {
		if (!is(spec, "colspec"))
			continue;
		s = attr(spec, "colwidth");
		if (s && i < cols && g_ascii_strtod(s, NULL) > 0)
			t->weights[i] = g_ascii_strtod(s, NULL);
		g_free(s);
		i++;
	}

	grid = gtk_table_new(1, cols, FALSE);
	gtk_table_set_row_spacings(GTK_TABLE(grid), 1);
	gtk_table_set_col_spacings(GTK_TABLE(grid), 1);
	gtk_container_set_border_width(GTK_CONTAINER(grid), 1);
	frame = gtk_event_box_new();
	gtk_widget_modify_bg(frame, GTK_STATE_NORMAL, &line);
	gtk_container_add(GTK_CONTAINER(frame), grid);

	busy = g_array_new(FALSE, TRUE, sizeof(int));
	g_array_set_size(busy, cols);
	for (part = tgroup->children; part; part = part->next) {
		if (!is(part, "thead tbody tfoot"))
			continue;
		for (row = part->children; row; row = row->next) {
			if (!is(row, "row"))
				continue;
			col = 0;
			for (e = row->children; e; e = e->next) {
				Cell cell;
				GString *text;
				int first, last, more;

				if (!is(e, "entry"))
					continue;
				while (col < cols && g_array_index(busy, int, col) > 0)
					col++;
				s = attr(e, "namest");
				s2 = attr(e, "nameend");
				first = named_column(tgroup, s);
				last = named_column(tgroup, s2);
				g_free(s);
				g_free(s2);
				if (first >= col && first < cols)
					col = first;
				if (col >= cols)
					break;
				cell.col = col;
				cell.span = CLAMP(last - col + 1, 1, cols - col);
				s = attr(e, "morerows");
				more = s ? CLAMP(atoi(s), 0, 1000) : 0;
				g_free(s);

				text = g_string_new(NULL);
				cell_text(text, e);
				while (text->len && g_ascii_isspace(text->str[text->len - 1]))
					g_string_truncate(text, text->len - 1);
				if (is(part, "thead")) {
					g_string_prepend(text, "<b>");
					g_string_append(text, "</b>");
				}
				cell.label = gtk_label_new(NULL);
				gtk_label_set_markup(GTK_LABEL(cell.label), text->str);
				g_string_free(text, TRUE);
				gtk_label_set_line_wrap(GTK_LABEL(cell.label), TRUE);
				gtk_label_set_line_wrap_mode(GTK_LABEL(cell.label),
				    PANGO_WRAP_WORD_CHAR);
				gtk_label_set_selectable(GTK_LABEL(cell.label), TRUE);
				gtk_misc_set_alignment(GTK_MISC(cell.label), 0, 0);
				g_signal_connect(cell.label, "activate-link",
				    G_CALLBACK(on_cell_link), NULL);

				box = gtk_event_box_new();
				if (is(part, "thead"))
					gtk_widget_modify_bg(box, GTK_STATE_NORMAL, &head);
				else
					gtk_widget_modify_bg(box, GTK_STATE_NORMAL,
					    &gtk_widget_get_style(view)->base[GTK_STATE_NORMAL]);
				/* Not the label's own padding: it wraps as if without. */
				pad = gtk_alignment_new(0, 0, 1, 1);
				gtk_alignment_set_padding(GTK_ALIGNMENT(pad), 4, 4,
				    CELL_PAD, CELL_PAD);
				gtk_container_add(GTK_CONTAINER(pad), cell.label);
				gtk_container_add(GTK_CONTAINER(box), pad);
				gtk_table_attach(GTK_TABLE(grid), box, col, col + cell.span,
				    r, r + 1 + more, GTK_FILL, GTK_FILL, 0, 0);
				g_array_append_val(t->cells, cell);
				for (i = col; i < col + cell.span; i++)
					g_array_index(busy, int, i) = more + 1;
				col += cell.span;
			}
			for (i = 0; i < cols; i++)
				if (g_array_index(busy, int, i) > 0)
					g_array_index(busy, int, i)--;
			r++;
		}
	}
	g_array_free(busy, TRUE);

	end_paragraph(d);
	start_paragraph(d);
	mark_ids_in(tgroup);
	offset = end_offset();
	gtk_text_buffer_get_end_iter(buffer, &end);
	t->anchor = gtk_text_buffer_create_child_anchor(buffer, &end);
	tag_since(offset, d->tags->pdata[0]);
	size_table(t);
	gtk_text_view_add_child_at_anchor(GTK_TEXT_VIEW(view), frame, t->anchor);
	gtk_widget_show_all(frame);
	tables = g_slist_append(tables, t);
	end_paragraph(d);
}

/* ---- Blocks ------------------------------------------------------------ */

static void
draw_title(Draw *d, xmlNodePtr title, const char *style)
{
	if (!title)
		return;
	end_paragraph(d);
	push(d, tag(style));
	draw_children(d, title);
	end_paragraph(d);
	pop(d);
}

/* Everything of a block but its title (and a caller's exceptions). */
static void
draw_body(Draw *d, xmlNodePtr n)
{
	xmlNodePtr c;

	for (c = n->children; c; c = c->next)
		if (!is(c, "title titleabbrev") && !is_page(c))
			draw_node(d, c);
}

static void
draw_list(Draw *d, xmlNodePtr n)
{
	xmlNodePtr c;
	int number = 1;

	end_paragraph(d);
	draw_title(d, child(n, "title"), "caption");
	for (c = n->children; c; c = c->next) {
		if (!is(c, "listitem step")) {
			if (!is(c, "title"))
				draw_node(d, c);
			continue;
		}
		end_paragraph(d);
		d->margin += STEP;
		g_free(d->bullet);
		d->bullet = is(n, "orderedlist procedure substeps") ?
		    g_strdup_printf("%d.", number++) : g_strdup("•");
		draw_node(d, c);
		end_paragraph(d);
		g_free(d->bullet);
		d->bullet = NULL;
		d->margin -= STEP;
	}
}

static void
draw_varlist(Draw *d, xmlNodePtr n, const char *entries, const char *terms, const char *defs)
{
	xmlNodePtr e, c;

	end_paragraph(d);
	if (n != cur_page)	/* a glossary's is the page's */
		draw_title(d, child(n, "title"), "caption");
	for (e = n->children; e; e = e->next) {
		if (!is(e, entries)) {
			if (!is(e, "title"))
				draw_node(d, e);
			continue;
		}
		end_paragraph(d);
		mark_id(e);
		for (c = e->children; c; c = c->next) {
			if (is(c, terms)) {
				end_paragraph(d);
				push(d, tag("term"));
				draw_node(d, c);
				end_paragraph(d);
				pop(d);
			} else if (is(c, defs)) {
				d->margin += STEP;
				draw_node(d, c);
				end_paragraph(d);
				d->margin -= STEP;
			}
		}
	}
}

/* A note is marked by its icon, as in Yelp: no word to translate. */
static void
draw_admonition(Draw *d, xmlNodePtr n)
{
	const char *stock = is(n, "caution warning important") ?
	    GTK_STOCK_DIALOG_WARNING : GTK_STOCK_DIALOG_INFO;
	GdkPixbuf *pix = gtk_widget_render_icon(view, stock,
	    GTK_ICON_SIZE_LARGE_TOOLBAR, NULL);
	int offset;

	end_paragraph(d);
	offset = end_offset();
	d->margin += STEP;
	if (pix) {
		draw_pixbuf(d, pix);
		draw_text(d, " ");
		raw_insert(d, " ", 1);
		d->space = TRUE;
		g_object_unref(pix);
	}
	if (child(n, "title")) {
		push(d, tag("bold"));
		draw_children(d, child(n, "title"));
		pop(d);
		end_paragraph(d);
	}
	/* The first paragraph goes on the icon's line. */
	draw_body(d, n);
	end_paragraph(d);
	d->margin -= STEP;
	tag_since(offset, tag("note"));
}

static void
draw_section(Draw *d, xmlNodePtr n)
{
	static const char *styles[] = { "h2", "h3", "h4" };

	draw_title(d, child(n, "title"), styles[MIN(d->depth, 2)]);
	d->depth++;
	draw_body(d, n);
	end_paragraph(d);
	d->depth--;
}

static void
draw_person(Draw *d, xmlNodePtr n)
{
	static const char *parts[] = { "honorific", "firstname", "othername", "surname",
	    "corpauthor" };
	GString *s = g_string_new(NULL);
	xmlNodePtr aff = child(n, "affiliation"), name;
	char *t;
	guint i;

	name = child(n, "personname") ? child(n, "personname") : n;
	for (i = 0; i < G_N_ELEMENTS(parts); i++) {
		t = plain_text(child(name, parts[i]));
		if (*t)
			g_string_append_printf(s, "%s%s", s->len ? " " : "", t);
		g_free(t);
	}
	t = plain_text(child(aff, "orgname"));
	if (*t)
		g_string_append_printf(s, "%s%s", s->len ? ", " : "", t);
	g_free(t);
	if (s->len) {
		end_paragraph(d);
		d->margin += STEP;
		d->bullet = g_strdup("•");
		draw_text(d, s->str);
		end_paragraph(d);
		d->margin -= STEP;
	}
	g_string_free(s, TRUE);
}

/* The "About" page: who wrote the manual, its copyright and license. */
static void
draw_info(Draw *d, xmlNodePtr n)
{
	xmlNodePtr c, a;
	char *t;

	draw_title(d, child(n, "title"), "h2");
	for (c = n->children; c; c = c->next)
		if (is(c, "abstract"))
			draw_body(d, c);
	for (c = n->children; c; c = c->next) {
		if (is(c, "author editor othercredit corpauthor"))
			draw_person(d, c);
		else if (is(c, "authorgroup"))
			for (a = c->children; a; a = a->next)
				if (is(a, "author editor othercredit"))
					draw_person(d, a);
	}
	for (c = n->children; c; c = c->next) {
		if (!is(c, "copyright"))
			continue;
		end_paragraph(d);
		draw_text(d, "©");
		for (a = c->children; a; a = a->next)
			if (is(a, "year holder")) {
				t = plain_text(a);
				draw_text(d, " ");
				draw_text(d, t);
				g_free(t);
			}
		end_paragraph(d);
	}
	for (c = n->children; c; c = c->next)
		if (is(c, "legalnotice"))
			draw_node(d, c);
}

static const struct { const char *names, *tag; } inline_tags[] = {
	{ "guilabel guibutton guimenu guimenuitem guisubmenu guiicon keycap keysym "
	    "mousebutton interface accel", "bold" },
	{ "command filename literal userinput computeroutput option varname "
	    "systemitem prompt uri envar parameter function constant", "mono" },
	{ "emphasis citetitle firstterm replaceable", "italic" },
};

static void
draw_node(Draw *d, xmlNodePtr n)
{
	char *s, *text;
	guint i;

	if (n->type == XML_TEXT_NODE || n->type == XML_CDATA_SECTION_NODE) {
		draw_text(d, (const char *)n->content);
		return;
	}
	if (n->type != XML_ELEMENT_NODE)
		return;

	/* These begin a line of their own: mark that one, not the last. */
	if (is(n, "figure informalfigure table informaltable example mediaobject "
	    "screenshot itemizedlist orderedlist variablelist procedure screen "
	    "programlisting " ADMONITIONS))
		end_paragraph(d);
	mark_id(n);

	for (i = 0; i < G_N_ELEMENTS(inline_tags); i++)
		if (is(n, inline_tags[i].names)) {
			draw_tagged(d, n, inline_tags[i].tag);
			return;
		}

	if (is(n, "indexterm remark titleabbrev shortcut revhistory screeninfo "
	    "colophon index toc anchor sectioninfo sect1info chapterinfo " INFO))
		;
	else if (is(n, "para simpara")) {
		/* The first of a list item or a note goes on its line. */
		if (!(d->open && is(n->parent, ADMONITIONS) &&
		    !xmlPreviousElementSibling(n)))
			end_paragraph(d);
		draw_children(d, n);
		end_paragraph(d);
	} else if (is(n, "link xref ulink")) {
		s = link_target(n, &text);
		if (s)
			draw_link(d, n, s, text);
		else
			draw_children(d, n);
		g_free(s);
		g_free(text);
	} else if (is(n, "menuchoice"))
		draw_joined(d, n, " ▸ ");
	else if (is(n, "keycombo"))
		draw_joined(d, n, "+");
	else if (is(n, "quote")) {
		draw_text(d, "“");
		draw_children(d, n);
		draw_text(d, "”");
	} else if (is(n, "citerefentry")) {
		draw_children(d, child(n, "refentrytitle"));
		if (child(n, "manvolnum")) {
			draw_text(d, "(");
			draw_children(d, child(n, "manvolnum"));
			draw_text(d, ")");
		}
	} else if (is(n, "footnote")) {
		s = plain_text(n);
		draw_text(d, " (");
		draw_text(d, s);
		draw_text(d, ")");
		g_free(s);
	} else if (is(n, "inlinemediaobject"))
		draw_media(d, n);
	else if (is(n, "mediaobject screenshot graphic")) {
		end_paragraph(d);
		if (is(n, "mediaobject"))
			draw_media(d, n);
		else
			draw_children(d, n);
		end_paragraph(d);
	} else if (is(n, "screen programlisting literallayout synopsis address")) {
		end_paragraph(d);
		d->margin += STEP;
		push(d, tag(is(n, "literallayout address") ? "verse" : "screen"));
		d->pre = TRUE;
		draw_children(d, n);
		d->pre = FALSE;
		end_paragraph(d);
		pop(d);
		d->margin -= STEP;
	} else if (is(n, "itemizedlist orderedlist procedure substeps"))
		draw_list(d, n);
	else if (is(n, "variablelist"))
		draw_varlist(d, n, "varlistentry", "term", "listitem");
	else if (is(n, "glossary glosslist glossdiv"))
		draw_varlist(d, n, "glossentry", "glossterm", "glossdef glosssee");
	else if (is(n, "qandaset qandadiv"))
		draw_varlist(d, n, "qandaentry", "question", "answer");
	else if (is(n, "table informaltable")) {
		draw_title(d, child(n, "title"), "caption");
		draw_body(d, n);
	} else if (is(n, "tgroup"))
		draw_tgroup(d, n);
	else if (is(n, ADMONITIONS))
		draw_admonition(d, n);
	else if (is(n, "section sect1 sect2 sect3 sect4 sect5 simplesect refsect1 "
	    "refsect2 legalnotice " CHAPTERS))
		draw_section(d, n);
	else if (is(n, "bridgehead"))
		draw_title(d, n, "h3");
	else if (is(n, "figure informalfigure example informalexample formalpara")) {
		draw_title(d, child(n, "title"), "caption");
		draw_body(d, n);
		end_paragraph(d);
	} else if (is(n, "blockquote epigraph highlights abstract")) {
		end_paragraph(d);
		d->margin += STEP;
		draw_body(d, n);
		end_paragraph(d);
		d->margin -= STEP;
	} else
		draw_children(d, n);	/* application, listitem, phrase, ... */
}

static void
draw_children(Draw *d, xmlNodePtr n)
{
	xmlNodePtr c;

	for (c = n ? n->children : NULL; c; c = c->next)
		draw_node(d, c);
}

/* Links to the pages under this one. */
static void
draw_contents(Draw *d, xmlNodePtr n, int levels)
{
	GtkTextTag *t;
	xmlNodePtr c;
	char *title;
	int pass;

	/* "About" comes first in the file and last in the contents. */
	for (pass = 0; pass < 2; pass++)
		for (c = n->children; c; c = c->next) {
			if (!is_page(c) || is(c, INFO) != (pass == 1))
				continue;
			title = title_of(c);
			end_paragraph(d);
			d->margin += STEP;
			d->bullet = g_strdup("•");
			t = gtk_text_buffer_create_tag(buffer, NULL, "foreground",
			    LINK_COLOR, "underline", PANGO_UNDERLINE_SINGLE, NULL);
			g_object_set_data(G_OBJECT(t), "page", c);
			start_paragraph(d);
			push(d, t);
			draw_text(d, *title ? title : "…");
			pop(d);
			end_paragraph(d);
			if (levels > 1)
				draw_contents(d, c, levels - 1);
			d->margin -= STEP;
			g_free(title);
		}
}

/* ---- The list of manuals ----------------------------------------------- */

static const char *desktop_manuals[] = { "user-guide", "gnome-access-guide", NULL };
static const char *license_manuals[] = { "gpl", "lgpl", "fdl", NULL };

static gboolean
in_list(const char *name, const char **list)
{
	for (; *list; list++)
		if (strcmp(name, *list) == 0)
			return TRUE;
	return FALSE;
}

static gint
by_title(gconstpointer a, gconstpointer b)
{
	const Manual *x = a, *y = b;
	int gx = in_list(x->name, desktop_manuals) ? 0 : in_list(x->name, license_manuals) ? 2 : 1;
	int gy = in_list(y->name, desktop_manuals) ? 0 : in_list(y->name, license_manuals) ? 2 : 1;

	return gx != gy ? gx - gy : g_utf8_collate(x->title, y->title);
}

/* The manuals, the desktop's first and the licenses last. */
static GList *
all_manuals(void)
{
	GDir *dir = g_dir_open(HELPDIR, 0, NULL);
	const char *name;
	GList *list = NULL;
	Manual *m;

	while (dir && (name = g_dir_read_name(dir)) != NULL)
		if (valid_name(name) && (m = load_manual(name)) != NULL)
			list = g_list_prepend(list, m);
	if (dir)
		g_dir_close(dir);
	return g_list_sort(list, by_title);
}

static void
draw_topics(Draw *d)
{
	GList *list = all_manuals(), *l;
	char *title = stock_word(GTK_STOCK_HELP), *href;

	push(d, tag("h1"));
	draw_text(d, title);
	end_paragraph(d);
	pop(d);
	for (l = list; l; l = l->next) {
		Manual *m = l->data;

		d->margin += STEP;
		d->bullet = g_strdup("•");
		href = g_strconcat("ghelp:", m->name, NULL);
		start_paragraph(d);
		draw_link(d, NULL, href, m->title);
		end_paragraph(d);
		d->margin -= STEP;
		g_free(href);
	}
	if (!list)
		draw_text(d, "No manuals are installed.");
	end_paragraph(d);
	g_free(title);
	g_list_free(list);
}

/* ---- Showing a page ----------------------------------------------------- */

static void
collect_anon_tag(GtkTextTag *t, gpointer list)
{
	char *name;

	g_object_get(t, "name", &name, NULL);
	if (!name)
		*(GSList **)list = g_slist_prepend(*(GSList **)list, t);
	g_free(name);
}

static void
clear_page(void)
{
	GtkTextTagTable *table = gtk_text_buffer_get_tag_table(buffer);
	GtkTextIter start, end;
	GtkTextMark *mark;
	GSList *anon = NULL, *l;
	GHashTableIter it;
	gpointer m;

	if (matches)
		g_array_set_size(matches, 0);
	match_index = -1;
	gtk_label_set_text(GTK_LABEL(find_status), "");

	/* The old page's marks (every id it could have). */
	if (cur_manual) {
		g_hash_table_iter_init(&it, cur_manual->ids);
		while (g_hash_table_iter_next(&it, &m, NULL)) {
			char *name = g_strconcat("id:", (char *)m, NULL);

			mark = gtk_text_buffer_get_mark(buffer, name);
			if (mark)
				gtk_text_buffer_delete_mark(buffer, mark);
			g_free(name);
		}
	}
	gtk_text_buffer_get_bounds(buffer, &start, &end);
	gtk_text_buffer_delete(buffer, &start, &end);
	gtk_text_tag_table_foreach(table, collect_anon_tag, &anon);
	for (l = anon; l; l = l->next)
		gtk_text_tag_table_remove(table, l->data);
	g_slist_free(anon);
	for (l = tables; l; l = l->next) {
		Table *t = l->data;

		g_array_free(t->cells, TRUE);
		g_free(t->weights);
		g_free(t);
	}
	g_slist_free(tables);
	tables = NULL;
}

static void
draw_page(void)
{
	Draw d = { 0 };
	char *title, *wtitle, *help;

	d.tags = g_ptr_array_new();
	g_ptr_array_add(d.tags, margin_tag(0, FALSE));
	help = stock_word(GTK_STOCK_HELP);
	if (!cur_manual) {
		draw_topics(&d);
		gtk_window_set_title(GTK_WINDOW(window), help);
	} else {
		title = title_of(cur_page);
		if (cur_page == cur_manual->root && !*title) {
			g_free(title);
			title = g_strdup(cur_manual->title);
		}
		push(&d, tag("h1"));
		draw_text(&d, title);
		end_paragraph(&d);
		pop(&d);
		if (is(cur_page, INFO))
			draw_info(&d, cur_page);
		else if (is(cur_page, "glossary"))
			draw_node(&d, cur_page);
		else {
			draw_body(&d, cur_page);
			end_paragraph(&d);
			draw_contents(&d, cur_page, 2);
		}
		end_paragraph(&d);
		wtitle = g_strdup_printf("%s - %s", cur_manual->title, help);
		gtk_window_set_title(GTK_WINDOW(window), wtitle);
		g_free(wtitle);
		g_free(title);
	}
	g_free(help);
	g_free(d.bullet);
	g_ptr_array_free(d.tags, TRUE);
}

/* The page before or after this one, in the order of the manual. */
static xmlNodePtr
next_page(xmlNodePtr n)
{
	xmlNodePtr c;

	for (c = n->children; c; c = c->next)
		if (is_page(c) && !is(c, INFO))
			return c;
	for (; n && n->parent && n->parent->type == XML_ELEMENT_NODE; n = n->parent)
		for (c = n->next; c; c = c->next)
			if (is_page(c) && !is(c, INFO))
				return c;
	return NULL;
}

static xmlNodePtr
previous_page(xmlNodePtr n)
{
	xmlNodePtr p, q;

	for (p = cur_manual->root; p && p != n; p = q)
		if ((q = next_page(p)) == n)
			return p;
	return NULL;
}

static void
update_actions(void)
{
	gboolean paged = cur_manual && !is(cur_page, INFO);

#define ENABLE(name, on) \
	gtk_action_set_sensitive(gtk_action_group_get_action(actions, name), (on))
	ENABLE("Back", !g_queue_is_empty(&back_places));
	ENABLE("Forward", !g_queue_is_empty(&forward_places));
	ENABLE("Topics", cur_manual != NULL);
	ENABLE("Contents", cur_manual && cur_page != cur_manual->root);
	ENABLE("NextPage", paged && next_page(cur_page));
	ENABLE("PreviousPage", paged && cur_page != cur_manual->root);
}

static void
fill_tree_from(Manual *m, xmlNodePtr n, GtkTreeIter *parent)
{
	GtkTreeIter iter;
	xmlNodePtr c;
	char *title;
	int pass;

	for (pass = 0; pass < 2; pass++)
		for (c = n->children; c; c = c->next) {
			if (!is_page(c) || is(c, INFO) != (pass == 1))
				continue;
			title = title_of(c);
			gtk_tree_store_append(store, &iter, parent);
			gtk_tree_store_set(store, &iter, COL_TITLE, title,
			    COL_NODE, c, COL_MANUAL, m, -1);
			g_free(title);
			fill_tree_from(m, c, &iter);
		}
}

static gboolean
select_if_current(GtkTreeModel *model, GtkTreePath *path, GtkTreeIter *iter, gpointer data)
{
	gpointer node;

	(void)data;
	gtk_tree_model_get(model, iter, COL_NODE, &node, -1);
	if (node != cur_page)
		return FALSE;
	gtk_tree_view_expand_to_path(GTK_TREE_VIEW(tree), path);
	gtk_tree_selection_select_iter(
	    gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), iter);
	gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(tree), path, NULL, FALSE, 0, 0);
	return TRUE;
}

/* The side pane: this manual's pages, or all manuals. */
static void
update_tree(gboolean refill)
{
	static gboolean filled;
	GtkTreeIter iter;
	GList *list, *l;

	tree_updating = TRUE;
	if (refill || !filled) {
		gtk_tree_store_clear(store);
		if (cur_manual) {
			gtk_tree_store_append(store, &iter, NULL);
			gtk_tree_store_set(store, &iter, COL_TITLE, cur_manual->title,
			    COL_NODE, cur_manual->root, COL_MANUAL, cur_manual, -1);
			fill_tree_from(cur_manual, cur_manual->root, NULL);
		} else {
			list = all_manuals();
			for (l = list; l; l = l->next) {
				Manual *m = l->data;

				gtk_tree_store_append(store, &iter, NULL);
				gtk_tree_store_set(store, &iter, COL_TITLE, m->title,
				    COL_NODE, m->root, COL_MANUAL, m, -1);
			}
			g_list_free(list);
		}
		filled = TRUE;
	}
	gtk_tree_selection_unselect_all(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)));
	if (cur_manual)
		gtk_tree_model_foreach(GTK_TREE_MODEL(store), select_if_current, NULL);
	tree_updating = FALSE;
}

static GtkAdjustment *
scroll_position(void)
{
	return gtk_scrolled_window_get_vadjustment(
	    GTK_SCROLLED_WINDOW(gtk_widget_get_parent(view)));
}

static guint scroll_source;
static double scroll_wanted;

static gboolean
restore_scroll(gpointer data)
{
	GtkAdjustment *adj = scroll_position();

	(void)data;
	scroll_source = 0;
	gtk_adjustment_set_value(adj, MIN(scroll_wanted,
	    gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj)));
	return FALSE;
}

/* Show the page; then scroll to a node on it, or to where it was. */
static void
show_place(Manual *m, xmlNodePtr page, xmlNodePtr n, double scroll)
{
	gboolean new_manual = m != cur_manual;
	GtkTextIter start;
	GtkTextMark *mark = NULL;
	char *id, *name;

	if (scroll_source)
		g_source_remove(scroll_source);
	scroll_source = 0;
	if (new_manual || page != cur_page || end_offset() == 0) {
		clear_page();
		cur_manual = m;
		cur_page = page;
		draw_page();
		update_tree(new_manual);
	}
	gtk_text_buffer_get_start_iter(buffer, &start);
	gtk_text_buffer_place_cursor(buffer, &start);
	/* The node's mark, or that of what it is in. */
	for (; n && n != page && !mark; n = n->parent) {
		if (!(id = attr(n, "id")))
			continue;
		name = g_strconcat("id:", id, NULL);
		mark = gtk_text_buffer_get_mark(buffer, name);
		g_free(name);
		g_free(id);
	}
	if (mark) {
		/* GtkTextView does this once the page is laid out. */
		gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(view), mark, 0, TRUE, 0, 0);
	} else if (scroll > 0) {
		scroll_wanted = scroll;
		/* After the view has laid out the whole page. */
		scroll_source = g_idle_add_full(GTK_TEXT_VIEW_PRIORITY_VALIDATE + 10,
		    restore_scroll, NULL, NULL);
	} else
		gtk_adjustment_set_value(scroll_position(), 0);
	update_actions();
}

static Place *
here(void)
{
	Place *p = g_new(Place, 1);

	p->manual = cur_manual;
	p->page = cur_page;
	p->scroll = gtk_adjustment_get_value(scroll_position());
	return p;
}

static void
forget(GQueue *places)
{
	g_queue_foreach(places, (GFunc)(void (*)(void))g_free, NULL);
	g_queue_clear(places);
}

/* Go to a page of a manual (or the page id is on; or the manual's first).
 * m == NULL: the list of manuals. */
static void
go_to(Manual *m, xmlNodePtr page, const char *id, gboolean record)
{
	xmlNodePtr n = m && id ? g_hash_table_lookup(m->ids, id) : NULL;

	if (n)
		page = page_of(n);
	if (m && !page)
		page = m->root;
	if (record) {
		g_queue_push_tail(&back_places, here());
		forget(&forward_places);
	}
	show_place(m, page, n, 0);
}

/* Returns FALSE if there is no such manual. */
static gboolean
open_address(const char *address, gboolean record)
{
	char *name, *id;
	Manual *m = NULL;

	if (parse_address(address, &name, &id)) {
		m = load_manual(name);
		if (m)
			go_to(m, NULL, id, record);
	}
	g_free(name);
	g_free(id);
	return m != NULL;
}

/* ---- Menus --------------------------------------------------------------- */

static void
on_travel(GtkAction *action, gpointer data)
{
	gboolean back = strcmp(gtk_action_get_name(action), "Back") == 0;
	GQueue *from = back ? &back_places : &forward_places;
	GQueue *to = back ? &forward_places : &back_places;
	Place *p = g_queue_pop_tail(from);

	(void)data;
	if (!p)
		return;
	g_queue_push_tail(to, here());
	show_place(p->manual, p->page, NULL, p->scroll);
	g_free(p);
}

static void
on_topics(void)
{
	if (cur_manual)
		go_to(NULL, NULL, NULL, TRUE);
}

static void
on_contents(void)
{
	if (cur_manual)
		go_to(cur_manual, cur_manual->root, NULL, TRUE);
}

static void
on_next_page(void)
{
	xmlNodePtr n = cur_manual ? next_page(cur_page) : NULL;

	if (n)
		go_to(cur_manual, n, NULL, TRUE);
}

static void
on_previous_page(void)
{
	xmlNodePtr n = cur_manual ? previous_page(cur_page) : NULL;

	if (n)
		go_to(cur_manual, n, NULL, TRUE);
}

static void
on_copy(void)
{
	GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(window));

	if (GTK_IS_LABEL(focus) || GTK_IS_ENTRY(focus))
		g_signal_emit_by_name(focus, "copy-clipboard");
	else
		gtk_text_buffer_copy_clipboard(buffer,
		    gtk_widget_get_clipboard(view, GDK_SELECTION_CLIPBOARD));
}

static void
on_select_all(void)
{
	GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(window));
	GtkTextIter start, end;

	if (GTK_IS_ENTRY(focus)) {
		gtk_editable_select_region(GTK_EDITABLE(focus), 0, -1);
		return;
	}
	gtk_text_buffer_get_bounds(buffer, &start, &end);
	gtk_text_buffer_select_range(buffer, &start, &end);
}

static void
on_about(void)
{
	gtk_show_about_dialog(GTK_WINDOW(window),
	    "program-name", "Help",
	    "logo-icon-name", "help-browser",
	    "version", VERSION,
	    "comments", "Reads the manuals of the GNOME 2.32 desktop.",
	    NULL);
}

static void
on_side_pane(GtkToggleAction *action)
{
	gtk_widget_set_visible(gtk_widget_get_parent(tree),
	    gtk_toggle_action_get_active(action));
}

/* ---- Find ----------------------------------------------------------------- */

static gunichar *
folded(const char *text, glong *len)
{
	gunichar *u = g_utf8_to_ucs4_fast(text, -1, len);
	glong i;

	for (i = 0; i < *len; i++)
		u[i] = g_unichar_tolower(u[i]);
	return u;
}

static void
add_matches(const char *text, const gunichar *what, glong wlen, int base, GtkWidget *label)
{
	glong len, i;
	gunichar *u = folded(text, &len);

	for (i = 0; wlen > 0 && i + wlen <= len; i++)
		if (memcmp(u + i, what, wlen * sizeof *u) == 0) {
			Match m = { label ? base : (int)i, label, i, i + wlen };

			g_array_append_val(matches, m);
			i += wlen - 1;
		}
	g_free(u);
}

static gint
by_offset(gconstpointer a, gconstpointer b)
{
	const Match *x = a, *y = b;

	return x->offset - y->offset;
}

static void
show_match(void)
{
	Match *m = &g_array_index(matches, Match, match_index);
	GtkAdjustment *adj = scroll_position();
	GtkTextIter start, end;
	double top, page;
	int y;

	if (!m->label) {
		gtk_text_buffer_get_iter_at_offset(buffer, &start, m->start);
		gtk_text_buffer_get_iter_at_offset(buffer, &end, m->end);
		gtk_text_buffer_select_range(buffer, &start, &end);
		gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(view), &start, 0.1, FALSE, 0, 0);
		return;
	}
	gtk_text_buffer_get_start_iter(buffer, &start);
	gtk_text_buffer_place_cursor(buffer, &start);
	gtk_label_select_region(GTK_LABEL(m->label), m->start, m->end);
	if (gtk_widget_translate_coordinates(m->label, view, 0, 0, NULL, &y)) {
		page = gtk_adjustment_get_page_size(adj);
		top = gtk_adjustment_get_value(adj) + y - page / 3;
		gtk_adjustment_set_value(adj, CLAMP(top, 0,
		    gtk_adjustment_get_upper(adj) - page));
	}
}

static void
find(int step)
{
	const char *text = gtk_entry_get_text(GTK_ENTRY(find_entry));
	GtkTextIter start, end;
	gunichar *what;
	glong wlen;
	GSList *l;
	char *page, *status;
	guint i;

	/* Labels keep a selection each: drop the last one's. */
	if (match_index >= 0 && match_index < (int)matches->len &&
	    g_array_index(matches, Match, match_index).label)
		gtk_label_select_region(GTK_LABEL(
		    g_array_index(matches, Match, match_index).label), 0, 0);
	if (step == 0 || matches->len == 0) {
		g_array_set_size(matches, 0);
		what = folded(text, &wlen);
		gtk_text_buffer_get_bounds(buffer, &start, &end);
		page = gtk_text_buffer_get_slice(buffer, &start, &end, TRUE);
		add_matches(page, what, wlen, 0, NULL);
		g_free(page);
		for (l = tables; l; l = l->next) {
			Table *t = l->data;

			gtk_text_buffer_get_iter_at_child_anchor(buffer, &start, t->anchor);
			for (i = 0; i < t->cells->len; i++) {
				GtkWidget *label = g_array_index(t->cells, Cell, i).label;

				add_matches(gtk_label_get_text(GTK_LABEL(label)), what,
				    wlen, gtk_text_iter_get_offset(&start), label);
			}
		}
		g_array_sort(matches, by_offset);
		g_free(what);
		match_index = step < 0 ? (int)matches->len - 1 : 0;
	} else
		match_index = (match_index + step + matches->len) % matches->len;
	if (matches->len == 0) {
		match_index = -1;
		gtk_text_buffer_get_start_iter(buffer, &start);
		gtk_text_buffer_place_cursor(buffer, &start);
		gtk_label_set_text(GTK_LABEL(find_status), *text ? "Not found" : "");
		return;
	}
	status = g_strdup_printf("%d / %u", match_index + 1, matches->len);
	gtk_label_set_text(GTK_LABEL(find_status), status);
	g_free(status);
	show_match();
}

static void
on_find(void)
{
	gtk_widget_show(find_bar);
	gtk_widget_grab_focus(find_entry);
}

static void
on_find_close(void)
{
	gtk_widget_hide(find_bar);
	gtk_widget_grab_focus(view);
}

static void
on_find_changed(void)
{
	find(0);
}

static void
on_find_next(void)
{
	if (!gtk_widget_get_visible(find_bar))
		on_find();
	else
		find(1);
}

static void
on_find_previous(void)
{
	if (!gtk_widget_get_visible(find_bar))
		on_find();
	else
		find(-1);
}

static gboolean
on_find_key(GtkWidget *w, GdkEventKey *event, gpointer data)
{
	(void)w; (void)data;
	if (event->keyval != GDK_KEY_Escape)
		return FALSE;
	on_find_close();
	return TRUE;
}

/* ---- The page's links ------------------------------------------------------ */

static GtkTextTag *
link_at(int x, int y)
{
	GtkTextIter iter;
	GdkRectangle where;
	GSList *tags, *l;
	GtkTextTag *found = NULL;
	int bx, by;

	gtk_text_view_window_to_buffer_coords(GTK_TEXT_VIEW(view), GTK_TEXT_WINDOW_WIDGET,
	    x, y, &bx, &by);
	gtk_text_view_get_iter_at_location(GTK_TEXT_VIEW(view), &iter, bx, by);
	/* Past the end of a line is still "at" its last character. */
	gtk_text_view_get_iter_location(GTK_TEXT_VIEW(view), &iter, &where);
	if (bx < where.x - 1 || bx > where.x + where.width + 1 ||
	    by < where.y || by > where.y + where.height)
		return NULL;
	tags = gtk_text_iter_get_tags(&iter);
	for (l = tags; l; l = l->next)
		if (g_object_get_data(l->data, "href") || g_object_get_data(l->data, "page"))
			found = l->data;
	g_slist_free(tags);
	return found;
}

static gboolean
on_motion(GtkWidget *w, GdkEventMotion *event, gpointer data)
{
	static gboolean over;
	gboolean now = link_at((int)event->x, (int)event->y) != NULL;

	(void)data;
	if (now != over) {
		over = now;
		gdk_window_set_cursor(gtk_text_view_get_window(GTK_TEXT_VIEW(w),
		    GTK_TEXT_WINDOW_TEXT), over ? hand_cursor : NULL);
	}
	return FALSE;
}

/* The page is redrawn after the view has finished with the click. */
static gboolean
go_to_page_later(gpointer page)
{
	go_to(cur_manual, page, NULL, TRUE);
	return FALSE;
}

static double press_x, press_y;

static gboolean
on_press(GtkWidget *w, GdkEventButton *event, gpointer data)
{
	(void)w; (void)data;
	press_x = event->x;
	press_y = event->y;
	return FALSE;
}

/* A click follows a link; a drag over it selects its text. */
static gboolean
on_release(GtkWidget *w, GdkEventButton *event, gpointer data)
{
	GtkTextTag *t;
	char *href;

	(void)w; (void)data;
	if (event->button != 1 || ABS(event->x - press_x) > 3 || ABS(event->y - press_y) > 3 ||
	    !(t = link_at((int)event->x, (int)event->y)))
		return FALSE;
	if (g_object_get_data(G_OBJECT(t), "page"))
		g_idle_add(go_to_page_later, g_object_get_data(G_OBJECT(t), "page"));
	else {
		href = g_strdup(g_object_get_data(G_OBJECT(t), "href"));
		g_idle_add(follow_later, href);
	}
	return FALSE;
}

static void
on_tree_selected(GtkTreeSelection *selection, gpointer data)
{
	GtkTreeModel *model;
	GtkTreeIter iter;
	gpointer node, manual;

	(void)data;
	/* In the list of manuals, selecting one does not open it: the arrow
	 * keys move through the list, and opening replaces it. */
	if (tree_updating || !cur_manual ||
	    !gtk_tree_selection_get_selected(selection, &model, &iter))
		return;
	gtk_tree_model_get(model, &iter, COL_NODE, &node, COL_MANUAL, &manual, -1);
	if (manual != cur_manual || node != cur_page)
		go_to(manual, node, NULL, TRUE);
}

static void
on_tree_activated(GtkTreeView *t, GtkTreePath *path)
{
	GtkTreeIter iter;
	gpointer node, manual;

	(void)t;
	if (!gtk_tree_model_get_iter(GTK_TREE_MODEL(store), &iter, path))
		return;
	gtk_tree_model_get(GTK_TREE_MODEL(store), &iter, COL_NODE, &node,
	    COL_MANUAL, &manual, -1);
	if (manual != cur_manual || node != cur_page)
		go_to(manual, node, NULL, TRUE);
}

static gboolean
size_tables(gpointer data)
{
	(void)data;
	g_slist_foreach(tables, (GFunc)(void (*)(void))size_table, NULL);
	return FALSE;
}

static void
on_view_size(GtkWidget *w, GtkAllocation *a, gpointer data)
{
	(void)w; (void)data;
	if (a->width == view_width)
		return;
	view_width = a->width;
	g_idle_add(size_tables, NULL);
}

/* ---- The window ------------------------------------------------------------- */

static const GtkActionEntry entries[] = {
	{ "File", NULL, "_File", NULL, NULL, NULL },
	{ "Edit", NULL, "_Edit", NULL, NULL, NULL },
	{ "View", NULL, "_View", NULL, NULL, NULL },
	{ "Go", NULL, "_Go", NULL, NULL, NULL },
	{ "Help", NULL, "_Help", NULL, NULL, NULL },
	{ "Close", GTK_STOCK_CLOSE, NULL, "<control>W", NULL, G_CALLBACK(gtk_main_quit) },
	{ "Copy", GTK_STOCK_COPY, NULL, "<control>C", NULL, G_CALLBACK(on_copy) },
	{ "SelectAll", GTK_STOCK_SELECT_ALL, NULL, "<control>A", NULL, G_CALLBACK(on_select_all) },
	{ "Find", GTK_STOCK_FIND, "_Find...", "<control>F", NULL, G_CALLBACK(on_find) },
	{ "FindNext", NULL, "Find Ne_xt", "<control>G", NULL, G_CALLBACK(on_find_next) },
	{ "FindPrevious", NULL, "Find Pre_vious", "<shift><control>G", NULL,
	    G_CALLBACK(on_find_previous) },
	{ "Back", GTK_STOCK_GO_BACK, NULL, "<alt>Left",
	    "Go to the page shown before", G_CALLBACK(on_travel) },
	{ "Forward", GTK_STOCK_GO_FORWARD, NULL, "<alt>Right",
	    "Go to the page shown next", G_CALLBACK(on_travel) },
	{ "Topics", GTK_STOCK_HOME, "_Help Topics", "<alt>Home",
	    "Show all manuals", G_CALLBACK(on_topics) },
	{ "Contents", GTK_STOCK_INDEX, "_Contents", NULL,
	    "Show the start of this manual", G_CALLBACK(on_contents) },
	{ "PreviousPage", NULL, "_Previous Page", "<control>Page_Up", NULL,
	    G_CALLBACK(on_previous_page) },
	{ "NextPage", NULL, "_Next Page", "<control>Page_Down", NULL,
	    G_CALLBACK(on_next_page) },
	{ "About", GTK_STOCK_ABOUT, NULL, NULL, NULL, G_CALLBACK(on_about) },
};

static const GtkToggleActionEntry toggles[] = {
	{ "SidePane", NULL, "Side _Pane", "F9", NULL, G_CALLBACK(on_side_pane), TRUE },
};

static const char ui[] =
"<ui>"
" <menubar name='Menu'>"
"  <menu action='File'><menuitem action='Close'/></menu>"
"  <menu action='Edit'>"
"   <menuitem action='Copy'/><menuitem action='SelectAll'/><separator/>"
"   <menuitem action='Find'/><menuitem action='FindPrevious'/><menuitem action='FindNext'/>"
"  </menu>"
"  <menu action='View'><menuitem action='SidePane'/></menu>"
"  <menu action='Go'>"
"   <menuitem action='Back'/><menuitem action='Forward'/><separator/>"
"   <menuitem action='PreviousPage'/><menuitem action='NextPage'/>"
"   <menuitem action='Contents'/><separator/>"
"   <menuitem action='Topics'/>"
"  </menu>"
"  <menu action='Help'><menuitem action='About'/></menu>"
" </menubar>"
" <toolbar name='Tools'>"
"  <toolitem action='Back'/><toolitem action='Forward'/><separator/>"
"  <toolitem action='Topics'/>"
" </toolbar>"
"</ui>";

static void
create_tags(void)
{
#define TAG(name, ...) gtk_text_buffer_create_tag(buffer, name, __VA_ARGS__, NULL)
#define HEADING(name, scale, above, below) \
	TAG(name, "weight", PANGO_WEIGHT_BOLD, "scale", scale, "foreground", TITLE_COLOR, \
	    "pixels-above-lines", above, "pixels-below-lines", below)
	HEADING("h1", PANGO_SCALE_XX_LARGE, 10, 10);
	HEADING("h2", PANGO_SCALE_X_LARGE, 14, 6);
	HEADING("h3", PANGO_SCALE_LARGE, 10, 4);
	HEADING("h4", PANGO_SCALE_MEDIUM, 8, 3);
	TAG("caption", "weight", PANGO_WEIGHT_BOLD, "pixels-above-lines", 8);
	TAG("term", "weight", PANGO_WEIGHT_BOLD, "pixels-below-lines", 2);
	TAG("bold", "weight", PANGO_WEIGHT_BOLD);
	TAG("italic", "style", PANGO_STYLE_ITALIC);
	TAG("mono", "family", "monospace");
	TAG("screen", "family", "monospace", "paragraph-background", "#f2f2ee",
	    "pixels-above-lines", 0, "pixels-below-lines", 0, "wrap-mode", GTK_WRAP_WORD_CHAR);
	TAG("verse", "pixels-above-lines", 0, "pixels-below-lines", 0);
	TAG("note", "paragraph-background", "#f3f6fa");
}

static void
create_window(void)
{
	GtkWidget *box, *paned, *scroll, *w;
	GtkUIManager *manager;
	GtkCellRenderer *cell;
	GError *error = NULL;

	/* The links in tables (labels) look like the others. */
	gtk_rc_parse_string("style \"help-links\" { GtkWidget::link-color = \"" LINK_COLOR
	    "\" GtkWidget::visited-link-color = \"" LINK_COLOR "\" }\n"
	    "class \"GtkLabel\" style \"help-links\"\n");
	window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_default_size(GTK_WINDOW(window), 820, 600);
	gtk_window_set_icon_name(GTK_WINDOW(window), "help-browser");
	g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);

	box = gtk_vbox_new(FALSE, 0);
	gtk_container_add(GTK_CONTAINER(window), box);

	/* The tree is made before the menus: Side Pane shows and hides it. */
	store = gtk_tree_store_new(N_COLS, G_TYPE_STRING, G_TYPE_POINTER, G_TYPE_POINTER);
	tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
	gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(tree), FALSE);
	cell = gtk_cell_renderer_text_new();
	g_object_set(cell, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, NULL,
	    cell, "text", COL_TITLE, NULL);
	gtk_tree_view_set_tooltip_column(GTK_TREE_VIEW(tree), -1);
	g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), "changed",
	    G_CALLBACK(on_tree_selected), NULL);
	g_signal_connect(tree, "row-activated", G_CALLBACK(on_tree_activated), NULL);

	actions = gtk_action_group_new("Help");
	gtk_action_group_add_actions(actions, entries, G_N_ELEMENTS(entries), NULL);
	gtk_action_group_add_toggle_actions(actions, toggles, G_N_ELEMENTS(toggles), NULL);
	manager = gtk_ui_manager_new();
	gtk_ui_manager_insert_action_group(manager, actions, 0);
	gtk_window_add_accel_group(GTK_WINDOW(window), gtk_ui_manager_get_accel_group(manager));
	if (!gtk_ui_manager_add_ui_from_string(manager, ui, -1, &error))
		g_error("%s", error->message);
	gtk_box_pack_start(GTK_BOX(box), gtk_ui_manager_get_widget(manager, "/Menu"),
	    FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), gtk_ui_manager_get_widget(manager, "/Tools"),
	    FALSE, FALSE, 0);

	paned = gtk_hpaned_new();
	gtk_box_pack_start(GTK_BOX(box), paned, TRUE, TRUE, 0);
	scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
	    GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scroll), GTK_SHADOW_IN);
	gtk_container_add(GTK_CONTAINER(scroll), tree);
	gtk_paned_pack1(GTK_PANED(paned), scroll, FALSE, TRUE);
	gtk_paned_set_position(GTK_PANED(paned), 210);

	buffer = gtk_text_buffer_new(NULL);
	create_tags();
	view = gtk_text_view_new_with_buffer(buffer);
	gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
	gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(view), FALSE);
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
	gtk_text_view_set_right_margin(GTK_TEXT_VIEW(view), PAGE_MARGIN);
	gtk_text_view_set_pixels_above_lines(GTK_TEXT_VIEW(view), 3);
	gtk_text_view_set_pixels_below_lines(GTK_TEXT_VIEW(view), 5);
	gtk_text_view_set_pixels_inside_wrap(GTK_TEXT_VIEW(view), 2);
	g_signal_connect(view, "motion-notify-event", G_CALLBACK(on_motion), NULL);
	g_signal_connect(view, "button-press-event", G_CALLBACK(on_press), NULL);
	g_signal_connect(view, "button-release-event", G_CALLBACK(on_release), NULL);
	g_signal_connect(view, "size-allocate", G_CALLBACK(on_view_size), NULL);
	scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
	    GTK_POLICY_AUTOMATIC, GTK_POLICY_ALWAYS);
	gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scroll), GTK_SHADOW_IN);
	gtk_container_add(GTK_CONTAINER(scroll), view);
	gtk_paned_pack2(GTK_PANED(paned), scroll, TRUE, TRUE);
	view_width = 820 - 210 - 30;	/* until the window is laid out */

	find_bar = gtk_hbox_new(FALSE, 6);
	gtk_container_set_border_width(GTK_CONTAINER(find_bar), 3);
	w = gtk_button_new();
	gtk_button_set_image(GTK_BUTTON(w),
	    gtk_image_new_from_stock(GTK_STOCK_CLOSE, GTK_ICON_SIZE_MENU));
	gtk_button_set_relief(GTK_BUTTON(w), GTK_RELIEF_NONE);
	g_signal_connect(w, "clicked", G_CALLBACK(on_find_close), NULL);
	gtk_box_pack_start(GTK_BOX(find_bar), w, FALSE, FALSE, 0);
	find_entry = gtk_entry_new();
	g_signal_connect(find_entry, "changed", G_CALLBACK(on_find_changed), NULL);
	g_signal_connect(find_entry, "activate", G_CALLBACK(on_find_next), NULL);
	g_signal_connect(find_entry, "key-press-event", G_CALLBACK(on_find_key), NULL);
	gtk_box_pack_start(GTK_BOX(find_bar), find_entry, FALSE, FALSE, 0);
	w = gtk_button_new_with_mnemonic("_Previous");
	g_signal_connect(w, "clicked", G_CALLBACK(on_find_previous), NULL);
	gtk_box_pack_start(GTK_BOX(find_bar), w, FALSE, FALSE, 0);
	w = gtk_button_new_with_mnemonic("_Next");
	g_signal_connect(w, "clicked", G_CALLBACK(on_find_next), NULL);
	gtk_box_pack_start(GTK_BOX(find_bar), w, FALSE, FALSE, 0);
	find_status = gtk_label_new(NULL);
	gtk_box_pack_start(GTK_BOX(find_bar), find_status, FALSE, FALSE, 0);
	gtk_widget_show_all(find_bar);
	gtk_widget_hide(find_bar);
	gtk_widget_set_no_show_all(find_bar, TRUE);
	gtk_box_pack_start(GTK_BOX(box), find_bar, FALSE, FALSE, 0);

	hand_cursor = gdk_cursor_new(GDK_HAND2);
	gtk_widget_show_all(box);
	gtk_widget_grab_focus(view);
}

int
main(int argc, char **argv)
{
	char **addresses = NULL, *text;
	GOptionEntry options[] = {
		{ G_OPTION_REMAINING, 0, 0, G_OPTION_ARG_STRING_ARRAY, &addresses,
		    NULL, "[ghelp:MANUAL[?SECTION]]" },
		{ NULL, 0, 0, 0, NULL, NULL, NULL }
	};
	GError *error = NULL;
	gboolean found = FALSE;

	if (!gtk_init_with_args(&argc, &argv, NULL, options, NULL, &error)) {
		g_printerr("gnome-help2: %s\n", error ? error->message : "cannot open display");
		return 1;
	}
	manuals = g_hash_table_new(g_str_hash, g_str_equal);
	matches = g_array_new(FALSE, FALSE, sizeof(Match));
	create_window();
	if (addresses && addresses[0])
		found = open_address(addresses[0], FALSE);
	if (!found)
		go_to(NULL, NULL, NULL, FALSE);
	gtk_widget_show(window);
	if (addresses && addresses[0] && !found) {
		text = g_strdup_printf("There is no manual at “%s”.", addresses[0]);
		show_error("This manual is not installed", text);
		g_free(text);
	}
	gtk_main();
	return 0;
}
