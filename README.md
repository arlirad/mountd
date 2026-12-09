# mountd

One-shot mount service for Astia. It reads every `*.yaml` file under
`/etc/mountd` (or the directory given with `--config DIR`), mounts the
entries in file-name order, and exits.

An entry whose `target` is `/` pivots the root instead of mounting over it:
the filesystem is mounted at `/tmp/mountd/root`, and `pivot_root()` moves the
old tree to `/old-root`.

## Configuration

```yaml
# /etc/mountd/10-run.yaml
description: volatile runtime state
type: tmpfs
target: /run
source: nodes=256
create: yes
mode: 0755
required: yes
```

| key | default | meaning |
| --- | --- | --- |
| `type` | required | filesystem type passed to `mount(2)` |
| `target` | required | absolute mount point |
| `source` | empty | device, image or filesystem-specific source |
| `description` | empty | logged only |
| `create` | `yes` | create the target directory first |
| `mode` | `0755` | mode of a created target (octal) |
| `uid` / `gid` | `0` | owner of a created target |
| `required` | `yes` | `no` turns a failure into a logged skip |

The parser accepts a flat `key: value` subset: one level, comments, and
single- or double-quoted scalars. Nested maps and lists are not supported.
Unknown keys are errors.

## Ordering

File names sort bytewise, so numeric prefixes (`10-`, `20-`) define the order.
A `/` entry always runs first regardless of its name.

## Build

```sh
ASTIA_SYSROOT=/path/to/sysroot ASTIA_CRT0=/path/to/crt0.o sh build.sh
```

Host tests for the parser:

```sh
sh tests/run.sh
```
