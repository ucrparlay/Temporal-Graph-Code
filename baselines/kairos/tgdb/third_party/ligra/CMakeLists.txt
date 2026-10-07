CMAKE_MINIMUM_REQUIRED(VERSION 3.12)

include(ExternalProject)

ExternalProject_Add(ligra
    GIT_REPOSITORY "git@github.com:jmftrindade/ligra.git"
    GIT_TAG "master"
    BUILD_IN_SOURCE 1
    UPDATE_COMMAND ""
    CONFIGURE_COMMAND ""
    BUILD_COMMAND ""
    INSTALL_COMMAND ""
)

set(LIGRA_INCLUDE_DIRS
    ${CMAKE_CURRENT_BINARY_DIR}/ligra-prefix/src/ligra PARENT_SCOPE)
