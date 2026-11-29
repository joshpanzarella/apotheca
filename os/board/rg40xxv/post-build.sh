#!/bin/sh
# Runs after the packages are installed into the target, before the root
# file system image is made. $1 is the target folder.
set -eu
target="$1"

# Where the data partition is mounted (/etc/init.d/S05data).
mkdir -p "$target/data"

# Nothing runs that we did not ask for. Buildroot's own start-up scripts
# would start crond and the network scripts, try to write a random seed to
# the read-only root (seedrng), run sysctl with nothing to set, and load
# modules from a list we do not keep (our S02modules loads what the
# hardware asks for). avahi is started by apotheca-wifi, only while the WIFI
# PAGE has an address. Syslog and klog would write to a RAM disk nobody
# reads: our boot log takes dmesg itself.
for s in S01seedrng S20seedrng S01syslogd S02klogd S02sysctl S11modules \
         S40network S50crond S05avahi-setup.sh S50avahi-daemon; do
    rm -f "$target/etc/init.d/$s"
done

# What went into this build, for the boot log. (No date: the image is
# reproducible, so every date in it is Buildroot's fixed one.)
{
    echo "apotheca commit: ${APOTHECA_COMMIT:-unknown}"
    echo "buildroot: ${BR2_VERSION:-unknown}"
} > "$target/etc/apotheca-build"

# The card image's own build number (BUILD N, main's commits plus one, as
# dist/firmware/IMAGE_BUILD): the SET page shows it beside the app's build.
# Nothing written where it is not known (then the page shows the app's alone).
if [ -n "${APOTHECA_IMAGE_BUILD:-}" ]; then
    echo "$APOTHECA_IMAGE_BUILD" > "$target/etc/apotheca-image-build"
fi
