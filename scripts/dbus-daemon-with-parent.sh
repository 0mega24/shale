#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# A dbus-daemon for dbus-run-session (run-session.sh) that ends when its parent is killed.
exec setpriv --pdeathsig TERM dbus-daemon "$@"
