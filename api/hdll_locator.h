// 本文件为 BackendMathLibrary 自写代码（非 Microsoft/calculator 源码）。
// hdll_locator.h — locate dependency DLLs through the HDLL environment variable.
//
// The HDLL tree is shared by every MDRenderer-family component: one root folder,
// with the DLLs grouped in app\, core\, doc\ and tools\. The root is named by an
// environment variable, three names are accepted (HDLL, HDLL_DIR, MD_HDLL, in that
// priority order) so a host that already uses one of the older names keeps working.
//
// Nothing here knows about the calculator engine or about CalcManager.dll: the
// caller passes the directory to fall back on, which keeps the pair of files
// reusable in another project as-is.

#pragma once

#include "host_platform.h"
#include <string>

namespace bm_hdll {

// Root of the HDLL tree, taken from the environment. Empty when no variable is
// set, when the value is empty, or when it does not name an existing directory.
// The value is expanded, so `%LOCALAPPDATA%\HDLL` works.
const char* root();

// Subdirectories of the root that are searched, in the documented order:
// "", "app", "core", "doc", "tools".
int subdir_count();
const char* subdir(int index);

// Full path of a DLL inside the HDLL tree. Empty when it is not there.
std::string hdll_path(const char* leaf);

// Full path of a DLL: the HDLL tree first, then fallback_dir. Empty when neither
// holds the file. A null or empty fallback_dir skips the fallback step.
std::string find_dll(const char* leaf, const char* fallback_dir);

// Same lookup as find_dll(), then LoadLibraryA on the result. Returns nullptr when
// the file is missing or cannot be loaded.
HMODULE load_dll(const char* leaf, const char* fallback_dir);

// Which half served the most recent find_dll()/load_dll() call on this thread:
// 1 = the HDLL tree, 0 = fallback_dir, -1 = not found. Used by the status exports
// so a host can tell whether it is running against the shared tree or a local copy.
int last_source();

// Full path served by the most recent successful lookup on this thread.
const char* last_path();

// 1 when the HDLL root exists and is a directory. Cheap, and does not depend on
// any particular DLL being present.
int root_ready();

} // namespace bm_hdll
