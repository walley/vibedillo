/*
 * File: file.c
 *
 * Copyright (C) 2024 Rodrigo Arias Mallo <rodarima@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <time.h>
#include <string.h>
#include <strings.h>
#include <limits.h>

#include "../msg.h"
#include "../chain.h"
#include "../klist.h"
#include "../url.h"
#include "IO.h"
#include "Url.h"
#include "iowatch.hh"
#include "dlib/dlib.h" /* dIsspace */

/* Forward declaration from capi.c */
typedef struct {
    DilloUrl *url;
    void *bw;
    char *server;
    char *datastr;
    int SockFD;
    int Flags;
    void *InfoSend;
    void *InfoRecv;
    int Ref;
} capi_conn_t;

typedef struct {
    int state;
    int file_fd;
    off_t file_size;
    off_t file_sent;
    char *path;
    char *url;
    int is_directory;
    DIR *dir;
    struct dirent *entry;
    char *buffer;
    int buffer_size;
    int buffer_pos;
    int buffer_len;
} FileConn;

#define FILE_STATE_START     0
#define FILE_STATE_HEADERS   1
#define FILE_STATE_BODY      2
#define FILE_STATE_DIR_ENTRY 3
#define FILE_STATE_DONE      4
#define FILE_STATE_ERROR     5

#define FILE_BUF_SIZE 16384

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static const char *File_content_type(const char *filename);
static int File_send_next_entry(FileConn *conn, ChainLink *Info);
static void File_generate_and_send(FileConn *conn, ChainLink *Info);
static char *File_normalize_path(const char *url);

/* Forward declaration */
void a_File_ccc(int Op, int Branch, int Dir, ChainLink *Info,
                void *Data1, void *Data2);

void a_File_ccc(int Op, int Branch, int Dir, ChainLink *Info,
                void *Data1, void *Data2)
{
    FileConn *conn;

    fprintf(stderr, "FILE_CCC: Op=%d Branch=%d Dir=%d\n", Op, Branch, Dir);
    dReturn_if_fail(a_Chain_check("a_File_ccc", Op, Branch, Dir, Info));

    if (Branch == 1) {
        if (Dir == BCK) {
            /* Write branch - not used for file protocol, immediately end */
            switch (Op) {
            case OpStart:
                /* File protocol doesn't send requests; create minimal capi_conn_t for Capi CCC's Branch 1 FWD OpEnd */
                {
                    capi_conn_t *capi_conn = dNew0(capi_conn_t, 1);
                    capi_conn->Ref = 1;
                    capi_conn->server = dStrdup("file");
                    capi_conn->InfoSend = NULL;
                    capi_conn->InfoRecv = NULL;
                    Info->LocalKey = capi_conn;
                    /* Immediately end this branch */
                    a_Chain_bcb(OpEnd, Info, NULL, NULL);
                }
                break;
            default:
                MSG_WARN("Unused CCC File 1B Op=%d\n", Op);
                break;
            }
        } else {  /* 1 FWD */
            /* Write-data status branch */
            switch (Op) {
            case OpAbort:
                conn = Info->LocalKey;
                if (conn->file_fd >= 0)
                    close(conn->file_fd);
                if (conn->dir)
                    closedir(conn->dir);
                dFree(conn->path);
                dFree(conn->url);
                dFree(conn->buffer);
                dFree(conn);
                a_Chain_fcb(OpAbort, Info, NULL, NULL);
                dFree(Info);
                break;
            default:
                MSG_WARN("Unused CCC File 1F\n");
                break;
            }
        }
    } else if (Branch == 2) {
        if (Dir == BCK) {
            /* Read branch - generate file data and send up via a_Chain_fcb */
            switch (Op) {
            case OpStart:
                MSG("FILE: Branch 2 BCK OpStart ENTERED\n");
                conn = dNew0(FileConn, 1);
                conn->state = FILE_STATE_START;
                conn->file_fd = -1;
                conn->file_size = 0;
                conn->file_sent = 0;
                conn->path = NULL;
                conn->url = NULL;
                conn->is_directory = 0;
                conn->dir = NULL;
                conn->entry = NULL;
                conn->buffer = dMalloc(FILE_BUF_SIZE);
                conn->buffer_size = FILE_BUF_SIZE;
                conn->buffer_pos = 0;
                conn->buffer_len = 0;
                Info->LocalKey = conn;
                /* Don't link IO - we generate data directly */
                /* a_Chain_link_new(Info, a_File_ccc, BCK, a_IO_ccc, 2, 2); */
                /* Get URL from capi_conn_t stored in Capi's chain link (Info->FcbInfo) */
                ChainLink *capi_info = (ChainLink*)Info->FcbInfo;
                capi_conn_t *capi_conn = (capi_conn_t*)capi_info->LocalKey;
                MSG("FILE: capi_conn=%p, capi_conn->url=%p\n", capi_conn, capi_conn ? capi_conn->url : NULL);
                if (capi_conn && capi_conn->url) {
                    conn->url = URL_STR(capi_conn->url);
                    MSG("FILE: Branch 2 BCK OpStart, url=%s\n", conn->url);
                    conn->path = File_normalize_path(conn->url);
                    MSG("FILE: normalized path=%s\n", conn->path ? conn->path : "NULL");
                    if (!conn->path) {
                        MSG("FILE: path normalization failed\n");
                        conn->state = FILE_STATE_ERROR;
                    } else {
                        struct stat sb;
                        MSG("FILE: calling stat on %s\n", conn->path);
                        if (stat(conn->path, &sb) != 0) {
                            MSG("FILE: stat failed: %s\n", strerror(errno));
                            conn->state = FILE_STATE_ERROR;
                        } else if (S_ISDIR(sb.st_mode)) {
                            MSG("FILE: is directory\n");
                            conn->is_directory = 1;
                            conn->dir = opendir(conn->path);
                            if (!conn->dir) {
                                MSG("FILE: opendir failed: %s\n", strerror(errno));
                                conn->state = FILE_STATE_ERROR;
                            } else {
                                conn->state = FILE_STATE_HEADERS;
                            }
                        } else {
                            MSG("FILE: is file, opening\n");
                            conn->file_fd = open(conn->path, O_RDONLY);
                            if (conn->file_fd < 0) {
                                MSG("FILE: open failed: %s\n", strerror(errno));
                                conn->state = FILE_STATE_ERROR;
                            } else {
                                conn->file_size = sb.st_size;
                                conn->state = FILE_STATE_HEADERS;
                            }
                        }
                    }
                } else {
                    MSG("FILE: capi_conn or url is NULL\n");
                    conn->state = FILE_STATE_ERROR;
                }
                /* Generate and send data immediately */
                MSG("FILE: Calling File_generate_and_send\n");
                File_generate_and_send(conn, Info);
                MSG("FILE: File_generate_and_send returned\n");
                break;
            case OpSend:
                conn = Info->LocalKey;
                if (Data2 && !strcmp(Data2, "FD")) {
                    /* Not used for file protocol */
                }
                break;
            case OpEnd:
            case OpAbort:
                conn = Info->LocalKey;
                if (conn->file_fd >= 0)
                    close(conn->file_fd);
                if (conn->dir)
                    closedir(conn->dir);
                dFree(conn->path);
                dFree(conn->url);
                dFree(conn->buffer);
                dFree(conn);
                /* Don't free Info - Capi CCC will free the chain link */
                break;
            default:
                MSG_WARN("Unused CCC File 2B\n");
                break;
            }
        } else {  /* 2 FWD */
            /* This should not be called for file protocol - data is sent from Branch 2 BCK */
            MSG_WARN("File 2F called unexpectedly Op=%d\n", Op);
        }
    }
}

/* Content type detection based on extension */
static const char *File_content_type(const char *filename)
{
    const char *ext = strrchr(filename, '.');
    if (!ext) return NULL;
    ext++;

    if (!strcasecmp(ext, "html") || !strcasecmp(ext, "htm") || !strcasecmp(ext, "xhtml"))
        return "text/html";
    if (!strcasecmp(ext, "txt"))
        return "text/plain";
    if (!strcasecmp(ext, "css"))
        return "text/css";
    if (!strcasecmp(ext, "js"))
        return "application/javascript";
    if (!strcasecmp(ext, "json"))
        return "application/json";
    if (!strcasecmp(ext, "xml"))
        return "application/xml";
    if (!strcasecmp(ext, "png"))
        return "image/png";
    if (!strcasecmp(ext, "jpg") || !strcasecmp(ext, "jpeg"))
        return "image/jpeg";
    if (!strcasecmp(ext, "gif"))
        return "image/gif";
    if (!strcasecmp(ext, "svg"))
        return "image/svg+xml";
    if (!strcasecmp(ext, "ico"))
        return "image/x-icon";
    if (!strcasecmp(ext, "pdf"))
        return "application/pdf";
    if (!strcasecmp(ext, "zip"))
        return "application/zip";
    if (!strcasecmp(ext, "gz"))
        return "application/gzip";
    if (!strcasecmp(ext, "tar"))
        return "application/x-tar";
    if (!strcasecmp(ext, "mp3"))
        return "audio/mpeg";
    if (!strcasecmp(ext, "mp4"))
        return "video/mp4";
    if (!strcasecmp(ext, "webm"))
        return "video/webm";
    if (!strcasecmp(ext, "woff"))
        return "font/woff";
    if (!strcasecmp(ext, "woff2"))
        return "font/woff2";
    if (!strcasecmp(ext, "ttf"))
        return "font/ttf";
    if (!strcasecmp(ext, "eot"))
        return "application/vnd.ms-fontobject";

    return NULL;
}

/* Normalize file: URL to a local path */
static char *File_normalize_path(const char *url)
{
    if (!url || strncasecmp(url, "file:", 5) != 0)
        return NULL;

    const char *path = url + 5;

    /* Skip //localhost/ */
    if (strncmp(path, "//localhost/", 12) == 0)
        path += 11;
    else if (strncmp(path, "//", 2) == 0) {
        /* Skip //hostname/ */
        path += 2;
        const char *p = strchr(path, '/');
        if (p) path = p;
        else path = "/";
    }

    /* Handle tilde expansion */
    if (path[0] == '~') {
        const char *home = getenv("HOME");
        if (home) {
            char *expanded = dStrconcat(home, path + 1, NULL);
            return expanded;
        }
    }

    /* Decode percent-encoding */
    Dstr *ds = dStr_sized_new(strlen(path) + 1);
    for (int i = 0; path[i]; ++i) {
        if (path[i] == '%' && path[i+1] && path[i+2]) {
            char hex[3] = { path[i+1], path[i+2], 0 };
            char c = (char)strtol(hex, NULL, 16);
            dStr_append_c(ds, c);
            i += 2;
        } else {
            dStr_append_c(ds, path[i]);
        }
    }
    char *result = ds->str;
    dStr_free(ds, 0);
    return result;
}

/* Generate and send file data based on current state */
static void File_generate_and_send(FileConn *conn, ChainLink *Info)
{
    DataBuf *dbuf;

    MSG("FILE: File_generate_and_send called, state=%d, Info=%p\n", conn->state, Info);

    while (1) {
        MSG("FILE: while loop, state=%d\n", conn->state);
        switch (conn->state) {
        case FILE_STATE_START:
            /* Already handled in OpStart, should not reach here */
            conn->state = FILE_STATE_ERROR;
            break;

        case FILE_STATE_HEADERS:
            if (conn->is_directory) {
                /* Send directory listing headers */
                char *header = "HTTP/1.1 200 OK\r\n"
                               "Content-Type: text/html\r\n"
                               "\r\n"
                               "<!DOCTYPE HTML>\n"
                               "<html><head><title>Directory listing</title></head>\n"
                               "<body><h1>Directory listing</h1>\n"
                               "<hr>\n";
                dbuf = a_Chain_dbuf_new(header, strlen(header), 0);
                MSG("FILE: sending directory headers via a_Chain_fcb\n");
                a_Chain_fcb(OpSend, Info, dbuf, "send_page_2eof");
                MSG("FILE: a_Chain_fcb returned\n");
                dFree(dbuf);
                conn->state = FILE_STATE_DIR_ENTRY;
            } else {
                /* Send file headers */
                const char *ct = File_content_type(conn->path);
                if (!ct) {
                    /* For text files without extension, default to text/plain */
                    const char *ext = strrchr(conn->path, '.');
                    if (!ext || strcmp(ext, ".passwd") == 0 || strcmp(ext, ".txt") == 0 || strcmp(ext, ".log") == 0 || strcmp(ext, ".conf") == 0 || strcmp(ext, ".cfg") == 0)
                        ct = "text/plain; charset=utf-8";
                    else
                        ct = "application/octet-stream";
                }
                struct stat sb;
                fstat(conn->file_fd, &sb);
                char header[512];
                int len = snprintf(header, sizeof(header),
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Type: %s\r\n"
                    "Content-Length: %lld\r\n"
                    "\r\n",
                    ct, (long long)sb.st_size);
                dbuf = a_Chain_dbuf_new(header, len, 0);
                MSG("FILE: sending file headers via a_Chain_fcb, Content-Type: %s\n", ct);
                a_Chain_fcb(OpSend, Info, dbuf, "send_page_2eof");
                MSG("FILE: a_Chain_fcb returned\n");
                dFree(dbuf);
                conn->state = FILE_STATE_BODY;
            }
            break;

        case FILE_STATE_DIR_ENTRY:
            /* Send directory entries */
            if (File_send_next_entry(conn, Info)) {
                DataBuf *dbuf = a_Chain_dbuf_new(conn->buffer, conn->buffer_len, 0);
                a_Chain_fcb(OpSend, Info, dbuf, "send_page_2eof");
                dFree(dbuf);
            } else {
                /* Done with directory */
                char *footer = "</body></html>\n";
                DataBuf *dbuf = a_Chain_dbuf_new(footer, strlen(footer), 0);
                a_Chain_fcb(OpSend, Info, dbuf, "send_page_2eof");
                dFree(dbuf);
                conn->state = FILE_STATE_DONE;
            }
            break;

        case FILE_STATE_BODY:
            /* Send file content */
            {
                int nread = read(conn->file_fd, conn->buffer, conn->buffer_size);
                MSG("FILE: read returned nread=%d, errno=%d\n", nread, errno);
                if (nread > 0) {
                    conn->buffer_len = nread;
                    DataBuf *dbuf = a_Chain_dbuf_new(conn->buffer, nread, 0);
                    a_Chain_fcb(OpSend, Info, dbuf, "send_page_2eof");
                    dFree(dbuf);
                    /* Continue loop to read next chunk */
                } else if (nread == 0) {
                    /* EOF */
                    MSG("FILE: EOF reached\n");
                    conn->state = FILE_STATE_DONE;
                } else {
                    /* Error */
                    MSG("FILE: read error: %s\n", strerror(errno));
                    conn->state = FILE_STATE_ERROR;
                }
            }
            break;

        case FILE_STATE_DONE:
            a_Chain_fcb(OpEnd, Info, NULL, NULL);
            return;

        case FILE_STATE_ERROR:
            /* Send error page */
            {
                char *error = "HTTP/1.1 404 Not Found\r\n"
                              "Content-Type: text/plain\r\n"
                              "\r\n"
                              "File not found\n";
                DataBuf *dbuf = a_Chain_dbuf_new(error, strlen(error), 0);
                a_Chain_fcb(OpSend, Info, dbuf, "send_page_2eof");
                dFree(dbuf);
                a_Chain_fcb(OpEnd, Info, NULL, NULL);
            }
            return;
        }
    }
}

/* Send next directory entry */
static int File_send_next_entry(FileConn *conn, ChainLink *Info)
{
    if (!conn->dir)
        return 0;

    conn->entry = readdir(conn->dir);
    if (!conn->entry)
        return 0;

    /* Skip . and .. */
    if (!strcmp(conn->entry->d_name, ".") || !strcmp(conn->entry->d_name, "..")) {
        return File_send_next_entry(conn, Info);
    }

    char fullpath[PATH_MAX];
    snprintf(fullpath, sizeof(fullpath), "%s/%s", conn->path, conn->entry->d_name);

    struct stat sb;
    if (stat(fullpath, &sb) != 0)
        return File_send_next_entry(conn, Info);

    const char *type = S_ISDIR(sb.st_mode) ? "Directory" : File_content_type(conn->entry->d_name);
    if (!type) type = "File";

    char *escaped_name = dStrdup(conn->entry->d_name);
    char *href = dStrconcat("file://", fullpath, NULL);

    conn->buffer_len = snprintf(conn->buffer, conn->buffer_size,
        "<a href='%s'>%s</a> %s %lld bytes<br>\n",
        href, escaped_name, type, (long long)sb.st_size);

    dFree(escaped_name);
    dFree(href);
    return 1;
}