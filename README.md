# DALi Font Explorer

Use a [DALi 3 desktop development environment](docs/USAGE.md) with `DESKTOP_PREFIX` set.

## Build

```bash
cd dali-font-explorer
cmake -DCMAKE_INSTALL_PREFIX=$DESKTOP_PREFIX .
make -j4
```

## Run

```bash
./dali-font-explorer
```
