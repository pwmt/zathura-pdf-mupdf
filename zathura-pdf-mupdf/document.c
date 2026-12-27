/* SPDX-License-Identifier: Zlib */

#include <mupdf/fitz.h>
#include <mupdf/pdf.h>

#include <glib-2.0/glib.h>
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "plugin.h"
#include <girara/log.h>
#include <girara/utils.h>

#define LENGTH(x) (sizeof(x) / sizeof((x)[0]))

/* route mupdf warnings to the girara log instead of raw stderr */
static void mupdf_warning_callback(void* GIRARA_UNUSED(user), const char* message) {
  girara_debug("mupdf: %s", message);
}

/* route mupdf errors to the girara log instead of raw stderr */
static void mupdf_error_callback(void* GIRARA_UNUSED(user), const char* message) {
  girara_error("mupdf: %s", message);
}

static char* file_attribute(const char* path, const char* attribute) {
  g_autoptr(GFile) file     = g_file_new_for_path(path);
  g_autoptr(GFileInfo) info = g_file_query_info(file, attribute, G_FILE_QUERY_INFO_NONE, NULL, NULL);
  if (info == NULL) {
    return NULL;
  }
  return g_strdup(g_file_info_get_attribute_string(info, attribute));
}

zathura_error_t pdf_document_open(zathura_document_t* document) {
  if (document == NULL) {
    return ZATHURA_ERROR_INVALID_ARGUMENTS;
  }

  mupdf_document_t* mupdf_document = calloc(1, sizeof(mupdf_document_t));
  if (mupdf_document == NULL) {
    return ZATHURA_ERROR_OUT_OF_MEMORY;
  }

  zathura_error_t error = ZATHURA_ERROR_OK;
  fz_var(error);

  g_mutex_init(&mupdf_document->mutex);

  mupdf_document->ctx = fz_new_context(NULL, NULL, FZ_STORE_DEFAULT);
  if (mupdf_document->ctx == NULL) {
    error = ZATHURA_ERROR_UNKNOWN;
    goto error_free;
  }

  fz_set_warning_callback(mupdf_document->ctx, mupdf_warning_callback, NULL);
  fz_set_error_callback(mupdf_document->ctx, mupdf_error_callback, NULL);

  /* open document */
  const char* path     = zathura_document_get_path(document);
  const char* password = zathura_document_get_password(document);

  /* remember which file is read, before it is opened */
  mupdf_document->file_id   = file_attribute(path, G_FILE_ATTRIBUTE_ID_FILE);
  mupdf_document->file_etag = file_attribute(path, G_FILE_ATTRIBUTE_ETAG_VALUE);

  fz_try(mupdf_document->ctx) {
    fz_register_document_handlers(mupdf_document->ctx);

    /* read user css from zathura/epub.css */
    g_autofree char* xdg_path = girara_get_xdg_path(XDG_CONFIG);
    if (xdg_path != NULL) {
      g_autofree char* css_path  = g_build_filename(xdg_path, "zathura", "epub.css", NULL);
      g_autofree gchar* user_css = NULL;
      if (g_file_get_contents(css_path, &user_css, NULL, NULL) == TRUE) {
        fz_set_user_css(mupdf_document->ctx, user_css);
      }
    }

    mupdf_document->document = fz_open_document(mupdf_document->ctx, path);
  }
  fz_catch(mupdf_document->ctx) {
    error = ZATHURA_ERROR_UNKNOWN;
    goto error_free;
  }

  if (mupdf_document->document == NULL) {
    error = ZATHURA_ERROR_UNKNOWN;
    goto error_free;
  }

  /* authenticate if password is required and given */
  fz_try(mupdf_document->ctx) {
    if (fz_needs_password(mupdf_document->ctx, mupdf_document->document) != 0) {
      if (password == NULL || fz_authenticate_password(mupdf_document->ctx, mupdf_document->document, password) == 0) {
        error = ZATHURA_ERROR_INVALID_PASSWORD;
      }
    }
  }
  fz_catch(mupdf_document->ctx) {
    error = ZATHURA_ERROR_UNKNOWN;
  }
  if (error != ZATHURA_ERROR_OK) {
    goto error_free;
  }

  fz_try(mupdf_document->ctx) {
    zathura_document_set_number_of_pages(document, fz_count_pages(mupdf_document->ctx, mupdf_document->document));
  }
  fz_catch(mupdf_document->ctx) {
    error = ZATHURA_ERROR_UNKNOWN;
    goto error_free;
  }
  zathura_document_set_data(document, mupdf_document);

  return ZATHURA_ERROR_OK;

error_free:

  if (mupdf_document != NULL) {
    g_mutex_clear(&mupdf_document->mutex);
    if (mupdf_document->document != NULL) {
      fz_drop_document(mupdf_document->ctx, mupdf_document->document);
    }
    if (mupdf_document->ctx != NULL) {
      fz_drop_context(mupdf_document->ctx);
    }

    g_free(mupdf_document->file_id);
    g_free(mupdf_document->file_etag);
    free(mupdf_document);
  }

  zathura_document_set_data(document, NULL);

  return error;
}

zathura_error_t pdf_document_free(zathura_document_t* document, void* data) {
  mupdf_document_t* mupdf_document = data;

  if (document == NULL || mupdf_document == NULL) {
    return ZATHURA_ERROR_INVALID_ARGUMENTS;
  }

  g_mutex_lock(&mupdf_document->mutex);

  fz_drop_document(mupdf_document->ctx, mupdf_document->document);
  fz_drop_context(mupdf_document->ctx);

  g_mutex_unlock(&mupdf_document->mutex);
  g_mutex_clear(&mupdf_document->mutex);

  g_free(mupdf_document->file_id);
  g_free(mupdf_document->file_etag);
  free(mupdf_document);
  zathura_document_set_data(document, NULL);

  return ZATHURA_ERROR_OK;
}

/* Replaces target with a complete file, so that a failure never leaves it truncated or half written. The new file is
 * created in a private directory next to the target. For an incremental save it starts as a copy of the target. */
static bool save_and_replace(mupdf_document_t* mupdf_document, pdf_document* pdf, const char* target, bool append) {
  GStatBuf target_stat;
  const bool exists = g_stat(target, &target_stat) == 0;
  /* renaming would replace devices and files that are write-protected */
  if (exists == true && (S_ISREG(target_stat.st_mode) == 0 || g_access(target, W_OK) != 0)) {
    return false;
  }

  g_autofree char* directory = g_strdup_printf("%s.XXXXXX", target);
  if (g_mkdtemp(directory) == NULL) {
    return false;
  }
  g_autofree char* temporary_path = g_build_filename(directory, "document.pdf", NULL);

  bool saved = true;
  if (append == true) {
    g_autoptr(GFile) source      = g_file_new_for_path(target);
    g_autoptr(GFile) destination = g_file_new_for_path(temporary_path);
    saved                        = g_file_copy(source, destination, G_FILE_COPY_NONE, NULL, NULL, NULL, NULL) == TRUE;
  }

  if (saved == true) {
    pdf_write_options opts = pdf_default_write_options;
    opts.do_incremental    = append == true ? 1 : 0;
    fz_try(mupdf_document->ctx) {
      pdf_save_document(mupdf_document->ctx, pdf, temporary_path, &opts);
    }
    fz_catch(mupdf_document->ctx) {
      saved = false;
    }
  }

  if (saved == true) {
    /* keep the permissions of the file that is replaced */
    if (exists == true) {
      g_chmod(temporary_path, target_stat.st_mode & 07777);
    }
    saved = g_rename(temporary_path, target) == 0;
  }
  if (saved == false) {
    g_unlink(temporary_path);
  }
  g_rmdir(directory);

  return saved;
}

zathura_error_t pdf_document_save_as(zathura_document_t* document, void* data, const char* path) {
  mupdf_document_t* mupdf_document = data;

  if (document == NULL || mupdf_document == NULL || path == NULL) {
    return ZATHURA_ERROR_INVALID_ARGUMENTS;
  }

  /* follow symbolic links, so that the file they point to is replaced and not the link */
  char* resolved     = realpath(path, NULL);
  const char* target = resolved != NULL ? resolved : path;

  /* the same file can have several names, so compare identities */
  g_autofree char* target_id = file_attribute(target, G_FILE_ATTRIBUTE_ID_FILE);
  const bool opened_file     = target_id != NULL && g_strcmp0(target_id, mupdf_document->file_id) == 0;
  bool unchanged             = false;
  if (opened_file == true) {
    g_autofree char* etag = file_attribute(target, G_FILE_ATTRIBUTE_ETAG_VALUE);
    unchanged             = g_strcmp0(etag, mupdf_document->file_etag) == 0;
  }

  zathura_error_t result = ZATHURA_ERROR_UNKNOWN;
  g_mutex_lock(&mupdf_document->mutex);
  pdf_document* pdf = pdf_document_from_fz_document(mupdf_document->ctx, mupdf_document->document);
  /* if the opened file was rewritten in place, the parts read from it from now on do not belong to this document */
  if (pdf != NULL && (opened_file == false || unchanged == true)) {
    /* Appending keeps the original bytes, but only works once: a second append from the same document writes a
     * broken file. */
    const bool append = opened_file == true && mupdf_document->appended == false &&
                        pdf_can_be_saved_incrementally(mupdf_document->ctx, pdf) != 0;
    if (save_and_replace(mupdf_document, pdf, target, append) == true) {
      mupdf_document->appended = mupdf_document->appended == true || append == true;
      result                   = ZATHURA_ERROR_OK;
    }
  }
  g_mutex_unlock(&mupdf_document->mutex);
  free(resolved);

  return result;
}

girara_list_t* pdf_document_get_information(zathura_document_t* document, void* data, zathura_error_t* error) {
  mupdf_document_t* mupdf_document = data;

  if (document == NULL || mupdf_document == NULL) {
    if (error != NULL) {
      *error = ZATHURA_ERROR_INVALID_ARGUMENTS;
    }
  }

  girara_list_t* list = zathura_document_information_entry_list_new();
  if (list == NULL) {
    if (error != NULL) {
      *error = ZATHURA_ERROR_UNKNOWN;
    }
    return NULL;
  }

  g_mutex_lock(&mupdf_document->mutex);
  fz_try(mupdf_document->ctx) {
    pdf_document* pdf_document = pdf_specifics(mupdf_document->ctx, mupdf_document->document);
    if (pdf_document == NULL) {
      girara_list_free(list);
      list = NULL;
      break;
    }

    pdf_obj* trailer   = pdf_trailer(mupdf_document->ctx, pdf_document);
    pdf_obj* info_dict = pdf_dict_get(mupdf_document->ctx, trailer, PDF_NAME(Info));

    /* get string values */
    typedef struct info_value_s {
      const char* property;
      zathura_document_information_type_t type;
    } info_value_t;

    static const info_value_t string_values[] = {
        {"Title", ZATHURA_DOCUMENT_INFORMATION_TITLE},     {"Author", ZATHURA_DOCUMENT_INFORMATION_AUTHOR},
        {"Subject", ZATHURA_DOCUMENT_INFORMATION_SUBJECT}, {"Keywords", ZATHURA_DOCUMENT_INFORMATION_KEYWORDS},
        {"Creator", ZATHURA_DOCUMENT_INFORMATION_CREATOR}, {"Producer", ZATHURA_DOCUMENT_INFORMATION_PRODUCER},
    };

    for (unsigned int i = 0; i < LENGTH(string_values); i++) {
      pdf_obj* value = pdf_dict_gets(mupdf_document->ctx, info_dict, string_values[i].property);
      if (value == NULL) {
        continue;
      }

      const char* str_value = pdf_to_text_string(mupdf_document->ctx, value);
      if (str_value == NULL || strlen(str_value) == 0) {
        continue;
      }

      zathura_document_information_entry_t* entry =
          zathura_document_information_entry_new(string_values[i].type, str_value);

      if (entry != NULL) {
        girara_list_append(list, entry);
      }
    }

    static const info_value_t time_values[] = {
        {"CreationDate", ZATHURA_DOCUMENT_INFORMATION_CREATION_DATE},
        {"ModDate", ZATHURA_DOCUMENT_INFORMATION_MODIFICATION_DATE},
    };

    for (unsigned int i = 0; i < LENGTH(time_values); i++) {
      pdf_obj* value = pdf_dict_gets(mupdf_document->ctx, info_dict, time_values[i].property);
      if (value == NULL) {
        continue;
      }

      const char* str_value = pdf_to_text_string(mupdf_document->ctx, value);
      if (str_value == NULL || strlen(str_value) == 0) {
        continue;
      }

      zathura_document_information_entry_t* entry =
          zathura_document_information_entry_new(time_values[i].type,
                                                 str_value // FIXME: Convert to common format
          );

      if (entry != NULL) {
        girara_list_append(list, entry);
      }
    }
  }
  fz_catch(mupdf_document->ctx) {
    if (error != NULL) {
      *error = ZATHURA_ERROR_UNKNOWN;
    }
    girara_list_free(list);
    list = NULL;
  }
  g_mutex_unlock(&mupdf_document->mutex);

  return list;
}
