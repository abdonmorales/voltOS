<?xml version="1.0"?>
<!-- gcalctool's manual is a set of Mallard pages, unlike the others: make
     it one DocBook article, for gnome-help2.  Run on index.page, with the
     names of the other pages in $pages ("a.page b.page ").  Handles the
     elements that manual uses. -->
<xsl:stylesheet version="1.0" xmlns:xsl="http://www.w3.org/1999/XSL/Transform"
    xmlns:m="http://projectmallard.org/1.0/" xmlns:exsl="http://exslt.org/common"
    exclude-result-prefixes="m exsl">
  <xsl:param name="pages"/>
  <xsl:param name="dir"/>
  <xsl:output method="xml" encoding="UTF-8"/>

  <xsl:variable name="all">
    <xsl:call-template name="load"><xsl:with-param name="names" select="$pages"/></xsl:call-template>
  </xsl:variable>
  <xsl:variable name="topics" select="exsl:node-set($all)/m:page"/>

  <xsl:template name="load">
    <xsl:param name="names"/>
    <xsl:if test="contains($names, ' ')">
      <xsl:copy-of select="document(concat($dir, '/', substring-before($names, ' ')))/m:page"/>
      <xsl:call-template name="load">
        <xsl:with-param name="names" select="substring-after($names, ' ')"/>
      </xsl:call-template>
    </xsl:if>
  </xsl:template>

  <xsl:template match="/m:page">
    <article id="{@id}">
      <title><xsl:apply-templates select="m:title/node()"/></title>
      <articleinfo>
        <xsl:for-each select="m:info/m:credit">
          <author><firstname><xsl:value-of select="m:name"/></firstname></author>
        </xsl:for-each>
      </articleinfo>
      <xsl:for-each select="m:section">
        <xsl:variable name="guide" select="concat('index#', @id)"/>
        <sect1 id="index-{@id}">
          <title><xsl:apply-templates select="m:title/node()"/></title>
          <xsl:for-each select="$topics[m:info/m:link[@type='guide']/@xref = $guide]">
            <xsl:call-template name="topic"/>
          </xsl:for-each>
        </sect1>
      </xsl:for-each>
    </article>
  </xsl:template>

  <!-- A page, and the pages that name it as their guide. -->
  <xsl:template name="topic">
    <xsl:variable name="id" select="@id"/>
    <section id="{$id}">
      <title><xsl:apply-templates select="m:title/node()"/></title>
      <xsl:apply-templates select="*[not(self::m:info or self::m:title)]"/>
      <xsl:for-each select="$topics[m:info/m:link[@type='guide']/@xref = $id]">
        <xsl:call-template name="topic"/>
      </xsl:for-each>
    </section>
  </xsl:template>

  <xsl:template match="m:section">
    <section>
      <xsl:if test="@id"><xsl:attribute name="id">
        <xsl:value-of select="concat(ancestor::m:page/@id, '-', @id)"/>
      </xsl:attribute></xsl:if>
      <title><xsl:apply-templates select="m:title/node()"/></title>
      <xsl:apply-templates select="*[not(self::m:info or self::m:title)]"/>
    </section>
  </xsl:template>
  <xsl:template match="m:p"><para><xsl:apply-templates/></para></xsl:template>
  <xsl:template match="m:example">
    <blockquote><xsl:apply-templates select="*"/></blockquote>
  </xsl:template>
  <xsl:template match="m:note"><note><xsl:apply-templates select="*"/></note></xsl:template>
  <xsl:template match="m:em"><emphasis><xsl:apply-templates/></emphasis></xsl:template>
  <xsl:template match="m:app"><application><xsl:apply-templates/></application></xsl:template>
  <xsl:template match="m:gui"><guilabel><xsl:apply-templates/></guilabel></xsl:template>
  <xsl:template match="m:guiseq"><menuchoice><xsl:apply-templates select="*"/></menuchoice></xsl:template>
  <xsl:template match="m:key"><keycap><xsl:apply-templates/></keycap></xsl:template>
  <!-- <keyseq><key>Ctrl</key>number</keyseq> has bare text in it. -->
  <xsl:template match="m:keyseq">
    <keycombo>
      <xsl:for-each select="m:key | text()[normalize-space()]">
        <xsl:choose>
          <xsl:when test="self::m:key"><xsl:apply-templates select="."/></xsl:when>
          <xsl:otherwise><phrase><xsl:value-of select="normalize-space()"/></phrase></xsl:otherwise>
        </xsl:choose>
      </xsl:for-each>
    </keycombo>
  </xsl:template>
  <xsl:template match="m:link">
    <link linkend="{translate(@xref, '#', '-')}"><xsl:apply-templates/></link>
  </xsl:template>
  <xsl:template match="m:table">
    <informaltable>
      <tgroup cols="{count(m:tr[1]/m:td)}">
        <tbody>
          <xsl:for-each select="m:tr">
            <row>
              <xsl:for-each select="m:td"><entry><xsl:apply-templates/></entry></xsl:for-each>
            </row>
          </xsl:for-each>
        </tbody>
      </tgroup>
    </informaltable>
  </xsl:template>
</xsl:stylesheet>
