/* DESCRIPTION: E93 Version Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef VERSION_H
#define VERSION_H

#define E93_NAME "E93"

// The version of E93, which the VER command shows. This is the only place
// of the version number: change it here for a new release (the git tags
// of the releases use the same numbers).
#define E93_VERSION "0.3.1"

// The git hash of the build, such as "5204962", with "-dirty" when the
// working tree had changes, or "unknown" when it was built without git.
// The Makefile writes it to build/gen/git_hash.h as E93_GIT_HASH.

// The VER command: shows the version, and the licenses with /V
void version_command(char * arguments);

#endif
