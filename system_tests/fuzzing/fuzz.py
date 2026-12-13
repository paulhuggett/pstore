#!/usr/bin/env python3
# ===- system_tests/fuzzing/fuzz.py ---------------------------------------===//
# *   __                *
# *  / _|_   _ ________ *
# * | |_| | | |_  /_  / *
# * |  _| |_| |/ / / /  *
# * |_|  \__,_/___/___| *
# *                     *
# ===----------------------------------------------------------------------===//
#
#  Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
#  See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
#  information.
#  SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# ===----------------------------------------------------------------------===//
from __future__ import print_function

import argparse
import errno
import os
import platform
import shutil
import subprocess
import tempfile

# The extra fluff that must be appended to the name of an executable program on Windows
xtension = '.exe' if platform.system () == 'Windows' else ''

def _find_tool (binary_dir, name):
    """Returns the absolute path of the executable 'name' in binary_dir. Raises an
    exception if it does not exist."""
    path = os.path.realpath (os.path.join (binary_dir, name + xtension))
    if not os.path.isfile (path) or not os.access (path, os.X_OK):
        raise RuntimeError ('"{0}" was not found or is not executable'.format (path))
    return path


def _setup (binary_dir, temp_dir, src_file):
    write_tool = _find_tool (binary_dir, 'pstore-write')
    setup_commands = [
        [ write_tool, '--compact=disabled', '--add=key1,value1', src_file ],
        [ write_tool, '--compact=disabled', '--add=key2,value2', src_file ],
    ]

    try:
        os.unlink (src_file)
    except OSError as osex:
        # do nothing if the file wasn't present.
        if osex.errno != errno.ENOENT:
            raise

    print ("Performing setup")
    for command in setup_commands:
        print (' '.join (command))
        subprocess.check_call (command, executable = command [0])
    print ("Setup complete")


def run_tests (name, binary_dir, temp_dir, iterations, args):
    print ('Running tests for {0}'.format (name))
    print ('binary_dir = "{0}"'.format (binary_dir))
    print ('temp_dir = "{0}"'.format (temp_dir))
    print ('iterations = {0}'.format (iterations))
    print ('args = {0}'.format (args))

    # The test name is used to form file names in temp_dir: it mustn't be able to escape that
    # directory.
    if name in ('', os.curdir, os.pardir) or os.path.basename (name) != name:
        raise RuntimeError ('test name "{0}" must not contain a path'.format (name))
    temp_dir = os.path.realpath (temp_dir)
    if not os.path.isdir (temp_dir):
        raise RuntimeError ('temp-dir "{0}" is not a directory'.format (temp_dir))

    src_file = os.path.join (temp_dir, name + '-src')
    fuzz_file = os.path.join (temp_dir, name + '-dest')

    _setup (binary_dir, temp_dir, src_file)

    # This script fuzzes pstore's own tools: the tool under test must be an executable in
    # binary_dir.
    binary_dir = os.path.realpath (binary_dir)
    tool = os.path.realpath (args [0])
    if os.path.dirname (tool) != binary_dir or not os.path.isfile (tool) or not os.access (tool, os.X_OK):
        raise RuntimeError ('"{0}" is not an executable in binary-dir "{1}"'.format (args [0], binary_dir))
    args = [ tool ] + args [1:] + [ fuzz_file ]

    # Fuzz the file
    mangle_exe = _find_tool (binary_dir, 'pstore-mangle')

    for count in range (1, iterations + 1):
        print ("Run {0}".format (count))

        # Starting with our "known good" file (src_file), make a copy so that
        # the mangler can do its evil work.
        shutil.copyfile (src_file, fuzz_file)

        try:
            subprocess.check_call ([ mangle_exe, fuzz_file ],
                                   executable = mangle_exe,
                                   shell = False)
        except subprocess.CalledProcessError as ex:
            print ("args {0}, return code={1}".format (' '.join (args), ex.returncode))
            if ex.returncode != 1:
                raise

        print ('Done')
        # Now run the tool under test. It's allowed to return 0 or 1 as success
        # or controlled failure. Anything else is a test failure.
        # The command comes from this script's own command line (a lit RUN line): running it is the
        # script's purpose. The executable is confined to binary_dir (above) and no shell is used.
        try:
            subprocess.check_call (args, # NOSONAR
                                   executable = args [0],
                                   shell = False)
        except subprocess.CalledProcessError as ex:
            print ("args {0}, return code={1}".format (' '.join (args), ex.returncode))
            if ex.returncode != 1:
                raise
        except OSError as osex:
            print ('An OSError was raised by subprocess.check_call()')
            print ('Arguments were: {0}'.format (args))
            print ('osex.keys()={0}'.format (dir (osex)))
            print ('filename="{0}"'.format (osex.filename))
            raise


def main ():
    parser = argparse.ArgumentParser ()
    parser.add_argument ('name', nargs = 1, help = 'The name of the test.')
    parser.add_argument ('args', nargs = '+', help = 'The command to run.')
    parser.add_argument ('--iterations', type = int, default = 100, help = 'The number of times that the data is fuzzed')
    parser.add_argument ('--temp-dir', default = tempfile.gettempdir (), help = 'The directory use for test files')
    parser.add_argument ('--binary-dir', default = '.', help = 'The directory in which binaries can be found')
    args = parser.parse_args ()
    command = args.args
    command [0] += xtension
    run_tests (args.name [0], args.binary_dir, args.temp_dir, args.iterations, command)

if __name__ == '__main__':
    main ()
