from distutils.sysconfig import get_python_inc
import platform
import os
import re
import subprocess
import ycm_core

DIR_OF_THIS_SCRIPT = os.path.abspath(os.path.dirname(__file__))
DIR_OF_THIRD_PARTY = os.path.join(DIR_OF_THIS_SCRIPT, 'third_party')
SOURCE_EXTENSIONS = ['.cc', '.c']

default_flags = [
    '-x', 'c++', '-std=c++14', '-Wall', '-Wextra', '-Werror', '-I.'
]

# See src/CMakeLists.txt for flag that generates compilation db.
database = ycm_core.CompilationDatabase(DIR_OF_THIS_SCRIPT)

# https://github.com/Valloric/YouCompleteMe/blob/master/README.md#faq
# https://github.com/Valloric/YouCompleteMe/issues/1018
system_includes = [
    '-isystem', '/usr/include/c++/v1', '-isystem', '/usr/include/c++/5.4.0',
    '-isystem', '/usr/include/x86_64-linux-gnu/c++/5.4.0', '-isystem',
    '/usr/include/c++/5.4.0/backward', '-isystem', '/usr/local/include',
    '-isystem', '/usr/lib/llvm-5.0/lib/clang/5.0.0/include', '-isystem',
    '/usr/include/x86_64-linux-gnu', '-isystem', '/usr/include'
]


def IsHeaderFile(filename):
    extension = os.path.splitext(filename)[1]
    return extension in ['.h']


def FindCorrespondingSourceFile(filename):
    if IsHeaderFile(filename):
        basename = os.path.splitext(filename)[0]
        for extension in SOURCE_EXTENSIONS:
            source_file = basename + extension
            if os.path.exists(source_file):
                return source_file

            test_file = basename + '_test' + extension
            if os.path.exists(test_file):
                return test_file
    return filename


def Settings(**kwargs):
    language = kwargs['language']

    # Only do this for C/C++ files.
    if language == 'cfamily':
        #        global system_includes
        #        if system_includes is None:
        #            system_includes = LoadSystemIncludes()

        filename = FindCorrespondingSourceFile(kwargs['filename'])
        compilation_info = database.GetCompilationInfoForFile(filename)

        # Return sensible default flags.
        if not compilation_info.compiler_flags_:
            return {
                'flags': default_flags + system_includes,
                'override_filename': filename
            }

        final_flags = list(compilation_info.compiler_flags_)
        return {
            'flags': final_flags + system_includes,
            'override_filename': filename
        }

    return {}
