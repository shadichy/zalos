#!/bin/sh
# Migrate app-private data between application IDs (e.g. after an id rename).
#
# REQUIREMENTS: rooted adb (adb root) or a rooted device shell.
#
# ORDER MATTERS: install the NEW app first (so its uid exists and its data dir
# is created), run this script, and only then consider uninstalling the OLD
# app. Uninstalling first destroys the data you wanted.
#
# Usage: migrate-app-data.sh <old.package> <new.package>
set -eu

OLD=${1:?old package id}
NEW=${2:?new package id}

adb shell "
set -e
test -d /data/data/$OLD || { echo \"no data dir for $OLD\"; exit 1; }
test -d /data/data/$NEW || { echo \"install $NEW first\"; exit 1; }

NEWUID=\$(stat -c %u /data/data/$NEW)
NEWGID=\$(stat -c %g /data/data/$NEW)
echo \"migrating $OLD -> $NEW (uid \$NEWUID:\$NEWGID)\"

# stop both apps while copying
am force-stop $OLD 2>/dev/null || true
am force-stop $NEW 2>/dev/null || true

# copy private data (preserve everything, then fix ownership)
cp -a /data/data/$OLD/. /data/data/$NEW/

# databases/cache must belong to the new uid; lib dir is managed by PM
chown -R \$NEWUID:\$NEWGID /data/data/$NEW
find /data/data/$NEW -type d -exec chmod 700 {} +
find /data/data/$NEW -type f -exec chmod 600 {} +
# the native lib symlink dir is created by the package manager; leave it

# shared prefs/DBs are fine; restore SELinux contexts so the app can read them
restorecon -R /data/data/$NEW

# external storage mirrors (media cache, downloads)
for SRC in /storage/emulated/0/Android/data/$OLD; do
  if [ -d \"\$SRC\" ]; then
    mkdir -p /storage/emulated/0/Android/data/$NEW
    cp -a \"\$SRC/.\" /storage/emulated/0/Android/data/$NEW/ || true
    NEWOWNER=\$(stat -c %u:%g /storage/emulated/0/Android/data/$NEW 2>/dev/null || true)
    [ -n \"\$NEWOWNER\" ] && chown -R \$NEWOWNER /storage/emulated/0/Android/data/$NEW 2>/dev/null || true
  fi
done

echo done
"
