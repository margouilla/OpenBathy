/* OpenBathy - libs/net : pas de journal d'accès dans CivetWeb (NO_FILESYSTEMS)
 * Copyright (C) 2026 Marcaurelio Franzetti <marcaurelio.franzetti@gmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Inclus par deps/civetweb-1.16/src/civetweb.c (MG_EXTERNAL_FUNCTION_log_access) : aucune adresse de client n'est
 * écrite nulle part. */
static void
log_access(const struct mg_connection *conn)
{
	(void)conn;
}
