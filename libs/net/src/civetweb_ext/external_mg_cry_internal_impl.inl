/* OpenBathy - libs/net : messages d'erreur de CivetWeb sans fichier journal (NO_FILESYSTEMS)
 * Copyright (C) 2026 Marcaurelio Franzetti <marcaurelio.franzetti@gmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Inclus par deps/civetweb-1.16/src/civetweb.c (MG_EXTERNAL_FUNCTION_mg_cry_internal_impl) : CivetWeb n'ouvre
 * aucun fichier ; le message est passé au rappel log_message s'il existe, sinon ignoré. */
static void
mg_cry_internal_impl(const struct mg_connection *conn,
                     const char *func,
                     unsigned line,
                     const char *fmt,
                     va_list ap)
{
	char buf[MG_BUF_LEN];
	(void)func;
	(void)line;
	mg_vsnprintf(conn, NULL, buf, sizeof(buf), fmt, ap);
	if ((conn != NULL) && (conn->phys_ctx != NULL)
	    && (conn->phys_ctx->callbacks.log_message != NULL)) {
		(void)conn->phys_ctx->callbacks.log_message(conn, buf);
	}
}
