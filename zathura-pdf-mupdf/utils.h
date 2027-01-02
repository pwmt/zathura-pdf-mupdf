/* SPDX-License-Identifier: Zlib */

#ifndef UTILS_H
#define UTILS_H

#include "plugin.h"

void mupdf_page_extract_text(mupdf_document_t* mupdf_document, mupdf_page_t* mupdf_page);

/**
 * Get the type and the target of a link. The mutex of the document has to be locked.
 *
 * @param mupdf_document The document
 * @param uri Link as stored by mupdf
 * @param target Is set to the target of the link
 * @return Type of the link, ZATHURA_LINK_INVALID if the target does not exist
 */
zathura_link_type_t mupdf_link_get_target(mupdf_document_t* mupdf_document, const char* uri,
                                          zathura_link_target_t* target);

#endif // UTILS_H
