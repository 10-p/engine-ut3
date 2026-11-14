#!/bin/sh
# Stands in for bwrap on the Linux editor's PATH (UnrealEd.sh says why): answers as a system does on which the
# sandbox tool cannot be used, so that GTK's image loading runs its helpers without it.
echo "bwrap: No permissions to create a new namespace" >&2
exit 1
