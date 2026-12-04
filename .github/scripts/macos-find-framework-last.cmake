# Loaded through the environment (CMAKE_TOOLCHAIN_FILE) by ci.yml's macOS
# OpenMS build only: look for a package's libraries and headers in the
# prefixes (the conda env) before macOS framework folders. The studio runner
# has a stale /Library/Frameworks/libcurl.framework (curl 7.61.1) that
# CMake's default (FIRST) found before the env's curl, and OpenMS needs
# curl >= 7.66 ("Could NOT find CURL: Found unsuitable version 7.61.1").
# GitHub's images have no such framework, so the install there is the same
# with or without this file. Kept out of build-openms.sh on purpose: the
# recipe's hash is part of the OpenMS cache key and of the pinned installs.
set(CMAKE_FIND_FRAMEWORK LAST)
