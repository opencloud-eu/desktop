#!/bin/bash

## log stdout stderr and set -x to a file
# exec > ~/OpenCloud-post-install.log
# exec 2>&1
# BASH_XTRACEFD=1
# set -x

LOGGED_IN_USER_ID=$(id -u "${USER}")

if [[ -f "${INSTALLER_TEMP}/OC_RESTART_NEEDED" ]]; then
    if [[ "${COMMAND_LINE_INSTALL}" = "" ]]; then
        /bin/launchctl kickstart "gui/${LOGGED_IN_USER_ID}/eu.opencloud.desktop"
    fi
fi

exit 0
