CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

include(ExternalProject)

ExternalProject_Add(
    pbbs
    GIT_REPOSITORY https://github.com/iu-parfunc/pbbs.git
    GIT_TAG master

    BUILD_IN_SOURCE 1

    UPDATE_COMMAND ""
    CONFIGURE_COMMAND ""
    BUILD_COMMAND ""
    INSTALL_COMMAND ""

    PATCH_COMMAND
        ${CMAKE_SOURCE_DIR}/../patches/patch_pbbs.sh <SOURCE_DIR>
)

set(PBBS_INCLUDE_DIRS
    ${CMAKE_CURRENT_BINARY_DIR}/pbbs-prefix/src
    PARENT_SCOPE
)