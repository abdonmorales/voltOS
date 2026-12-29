# OpenSun OS on FreeBSD (in progress)

The groundwork for moving OpenSun OS from Arch Linux to FreeBSD, planned for
OpenSun OS 2.0 (March or April 2027). The plan and its status are in
[`docs/freebsd-migration.md`](../docs/freebsd-migration.md).

```
package-map.tsv          every Arch package (packages/) and what replaces it
ports/<category>/<name>  OpenSun OS's ports overlay
tests/<name>.sh          test run on a port after it is installed
tools/
  check-package-map.sh   check the map against packages/ (CI)
  test-ports.sh          build, lint, package, install and test the overlay (CI, FreeBSD)
```

Nothing here is part of the Arch build or release.
