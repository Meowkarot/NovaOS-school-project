"""Create a UEFI-bootable ISO for Nova OS with PyCdlib."""

from pathlib import Path
import sys

import pycdlib


def main() -> None:
    project = Path(__file__).resolve().parent
    image_root = Path(sys.argv[1]).resolve()
    output_iso = Path(sys.argv[2]).resolve()

    kernel = image_root / "boot" / "kernel.elf"
    config = image_root / "boot" / "limine" / "limine.conf"
    efi_image = image_root / "boot" / "limine" / "limine-uefi-cd.bin"
    bootx64 = image_root / "EFI" / "BOOT" / "BOOTX64.EFI"

    for required in (kernel, config, efi_image, bootx64):
        if not required.is_file():
            raise SystemExit(f"Missing ISO input file: {required}")

    iso = pycdlib.PyCdlib()
    iso.new(interchange_level=3, joliet=3, rock_ridge="1.09")

    iso.add_directory("/BOOT", rr_name="boot")
    iso.add_directory("/BOOT/LIMINE", rr_name="limine")
    iso.add_directory("/EFI", rr_name="EFI")
    iso.add_directory("/EFI/BOOT", rr_name="BOOT")

    iso.add_file(str(kernel), iso_path="/BOOT/KERNEL.ELF;1", rr_name="kernel.elf")
    iso.add_file(str(config), iso_path="/BOOT/LIMINE/LIMINE.CONF;1", rr_name="limine.conf")
    iso.add_file(str(efi_image), iso_path="/BOOT/LIMINE/LIMINE.IMG;1", rr_name="limine-uefi-cd.bin")
    iso.add_file(str(bootx64), iso_path="/EFI/BOOT/BOOTX64.EFI;1", rr_name="BOOTX64.EFI")

    iso.add_eltorito(
        "/BOOT/LIMINE/LIMINE.IMG;1",
        platform_id=0xEF,
        efi=True,
        bootable=True,
    )
    iso.write(str(output_iso))
    iso.close()

    print(f"Created UEFI boot image: {output_iso}")


if __name__ == "__main__":
    main()

