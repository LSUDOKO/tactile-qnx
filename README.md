# Tactile

**A virtio multitouch driver for QNX 8.0.**

Tactile is a Touch DDK driver (`libmtouch-virtio.so`) that lets a QNX 8.0
guest use a virtio-input multitouch device, such as QEMU's
`-device virtio-multitouch-pci`. Touch events reach QNX Screen through the
standard `mtouch` service, so any Screen app gets real multi-finger input
inside a virtual machine.

Status: work in progress for the QNX Global Hackathon (Low-level Software).
See [PLAN.md](PLAN.md).

## Quick check (any Linux host)

```sh
make test       # parser and virtqueue unit tests
make check-qnx  # type-check the QNX sources against header stand-ins
```

## License

Apache-2.0. See [LICENSE](LICENSE).
