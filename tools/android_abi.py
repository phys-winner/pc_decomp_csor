"""Shared target and output layout for the native build and APK packager."""

API = 26
ARM32 = "armeabi-v7a"
ARM64 = "arm64-v8a"
ABIS = (ARM64, ARM32)


def target(abi):
    triple = {ARM32: "armv7a", ARM64: "aarch64"}[abi]
    return f"--target={triple}-linux-android{API}"


def subdir(path, abi):
    # Keep the existing paths for AArch64 experiments and release scripts.
    return path if abi == ARM64 else path / abi
