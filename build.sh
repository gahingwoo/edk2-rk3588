#!/bin/bash

function _help(){
    echo
    echo "Build EDK2 for Rockchip RK3588 platforms."
    echo
    echo "Usage: build.sh [options]"
    echo
    echo "Options:"
    echo "  -d, --device DEV            Build for DEV, or 'all'."
    echo "  -r, --release MODE          Release mode for building, default is 'DEBUG', 'RELEASE' alternatively."
    echo "  -t, --toolchain TOOLCHAIN   Set toolchain, default is 'GCC'."
    echo "  --open-tfa ENABLE           Use open-source TF-A submodule. Default: ${OPEN_TFA}"
    echo "  --tfa-flags \"FLAGS\"         Flags appended to open TF-A build process."
    echo "  --edk2-flags \"FLAGS\"        Flags appended to the EDK2 build process."
    echo "  --skip-patchsets            Skip applying upstream submodule patchsets during development."
    echo "  --extras                    Build the edk2-extras features: on-screen keyboard, Simplified Chinese menus, debug report."
    echo "  --usb-disk                  With --extras: USB disk mode as well. Off until it has a USB ID of its own (Rockchip.dsc.inc)."
    echo "  -C, --clean                 Clean workspace and output."
    echo "  -D, --distclean             Clean up all files that are not in repo."
    echo "  -h, --help                  Show this help."
    echo
    exit "${1}"
}

function _error() { echo "${@}" >&2; exit 1; }

function apply_patchset() {
    ${SKIP_PATCHSETS} && return 0

    local patches_dir="$1"
    local target_dir="$2"

    [ ! -d "${patches_dir}" ] && return 0

    if [ ! -d "${target_dir}" ]; then
        echo "Patchset target directory does not exist: ${target_dir}"
        return 1
    fi

    echo "Checking patchset ${patches_dir} for ${target_dir}"

    local patchset_name=$(basename "${patches_dir}")
    local patchset_marker="${target_dir}/.patchset_${patchset_name}"

    if [ ! -f "${patchset_marker}" ] || [ "${patches_dir}" -nt "${patchset_marker}" ]; then
        echo "Patchset needs to be (re)applied"
        if ! git -C "${target_dir}" reset --hard || ! git -C "${target_dir}" clean -xfd; then
            echo "Failed to reset git repository - aborting"
            return 1
        fi
    else
        echo "Patchset already applied - skipping"
        return 0
    fi

    local patch_file
    local patch_count=0

    for patch_file in "${patches_dir}"/*.patch; do
        [ -f "${patch_file}" ] || continue

        local patch_name=$(basename "${patch_file}")
        echo "Patch ${patch_count}: ${patch_name}"

        if patch -p1 -d "${target_dir}" < "${patch_file}"; then
            echo "  Successfully applied"
            ((patch_count++))
        else
            echo "  Failed to apply - aborting"
            return 1
        fi
    done

    touch "${patchset_marker}"

    echo "Patchset summary: ${patch_count} applied"
    return 0
}

function _build_idblock() {
    echo " => Building idblock.bin"

    #
    # A board can ship a U-Boot SPL of its own instead of Rockchip's binary
    # one: IDBLOADER in configs/<device>.conf names an idbloader.img (DDR
    # init blob + SPL, as U-Boot builds it).  A board that names one must
    # have it: falling back to the binary SPL would build an image that
    # boots but has lost what that SPL does (TaishanPi 4M: no "Armbian
    # (U-Boot)" boot option), and nothing would say so.
    #
    if [ -n "${IDBLOADER}" ] && [ ! -f "${IDBLOADER}" ]; then
        _error "${IDBLOADER} is missing (IDBLOADER in configs/${DEVICE}.conf)"
    fi
    if [ -n "${IDBLOADER}" ]; then
        [ "$(head -c 4 "${IDBLOADER}")" = "RKNS" ] || _error "${IDBLOADER} is not an idbloader (no RKNS header)"
        cp "${IDBLOADER}" ${WORKSPACE}/idblock.bin
        echo " => idblock.bin: ${IDBLOADER}"
        return 0
    fi
    IDBLOADER=""

    pushd ${WORKSPACE}

    FLASHFILES="FlashHead.bin FlashData.bin FlashBoot.bin"
    rm -f rk35*_spl_loader_*.bin idblock.bin rk35*_ddr_*.bin rk35*_usbplug*.bin UsbHead.bin ${FLASHFILES}

    DDRBIN_RKBIN=$(grep '^FlashData' ${ROOTDIR}/misc/rkbin/RKBOOT/${MINIALL_INI} | cut -d = -f 2-)
    SPL_RKBIN=$(grep '^FlashBoot' ${ROOTDIR}/misc/rkbin/RKBOOT/${MINIALL_INI} | cut -d = -f 2-)

    DDRBIN="${ROOTDIR}/misc/rkbin/${DDRBIN_RKBIN}"

    #
    # SPL v1.13 has broken SD card support!
    # Use v1.12 instead.
    #
    # SPL="${ROOTDIR}/misc/rkbin/${SPL_RKBIN}"
    SPL="${ROOTDIR}/misc/rk3588_spl_v1.12.bin"

    # Create idblock.bin
    ${ROOTDIR}/misc/tools/${MACHINE_TYPE}/mkimage -n rk3588 -T rksd -d ${DDRBIN}:${SPL} idblock.bin

    popd
    echo " => idblock.bin build done"
}

function _build_fit() {
    echo " => Building FIT"
    pushd ${WORKSPACE}

    BL31_RKBIN=$(grep '^PATH=.*_bl31_' ${ROOTDIR}/misc/rkbin/RKTRUST/${TRUST_INI} | cut -d = -f 2-)
    BL32_RKBIN=$(grep '^PATH=.*_bl32_' ${ROOTDIR}/misc/rkbin/RKTRUST/${TRUST_INI} | cut -d = -f 2-)

    BL31="${ROOTDIR}/misc/rkbin/${BL31_RKBIN}"
    BL32="${ROOTDIR}/misc/rkbin/${BL32_RKBIN}"

    if ${OPEN_TFA}; then
        BL31="${ROOTDIR}/arm-trusted-firmware/build/${TFA_PLAT}/${RELEASE_TYPE,,}/bl31/bl31.elf"
    fi

    rm -f bl31_0x*.bin ${WORKSPACE}/BL33_AP_UEFI.Fv ${SOC_L}_${DEVICE}_EFI.its

    ${ROOTDIR}/misc/extractbl31.py ${BL31}

    #
    # Emit one FIT image node per BL31 PT_LOAD segment.
    #
    # Which segments exist is up to the linker, and it moves with the TF-A
    # version: through v2.12 rk3588 produced a single writable segment plus
    # PMUSRAM, while v2.15 turns on the platform linker script and splits the
    # main one into separate read-only and read-write segments. A fixed list in
    # the .its silently drops any segment nobody thought to add -- BL31 is then
    # loaded with that part of itself missing and dies before it can report why.
    #
    # extractbl31.py names each file after its load address, zero padded to
    # eight hex digits, so sorting the names sorts them by address. The lowest
    # is where BL31 is entered and becomes the FIT's "firmware"; the rest have
    # to be listed as loadables or they are not loaded at all.
    #
    ATF_NODES="$(mktemp)"
    ATF_LOADABLES=""
    ATF_INDEX=0

    #
    # A mainline SPL enters BL31 at the "firmware" image's entry, and when
    # that has none, at the first loadable that has one: EDK2's.  Give
    # atf-1 BL31's ELF entry point so that cannot happen.
    #
    BL31_ENTRY=$(python3 -c 'import struct,sys; d=open(sys.argv[1],"rb").read(32); print(hex(struct.unpack("<Q",d[24:32])[0]))' "${BL31}")

    for ATF_SEG in $(ls bl31_0x*.bin 2>/dev/null | sort); do
        ATF_ADDR="${ATF_SEG#bl31_}"
        ATF_ADDR="${ATF_ADDR%.bin}"
        ATF_INDEX=$((ATF_INDEX + 1))

        cat >> "${ATF_NODES}" <<EOF
		atf-${ATF_INDEX} {
			description = "ARM Trusted Firmware";
			data = /incbin/("./${ATF_SEG}");
			type = "firmware";
			arch = "arm64";
			os = "arm-trusted-firmware";
			compression = "none";
			load = <${ATF_ADDR}>;
EOF
        if [ ${ATF_INDEX} -eq 1 ] && [ -n "${IDBLOADER}" ]; then
            printf '\t\t\tentry = <%s>;\n' "${BL31_ENTRY}" >> "${ATF_NODES}"
        fi
        cat >> "${ATF_NODES}" <<EOF
			hash {
				algo = "sha256";
			};
		};
EOF

        if [ ${ATF_INDEX} -gt 1 ]; then
            ATF_LOADABLES="${ATF_LOADABLES}\"atf-${ATF_INDEX}\", "
        fi
    done

    if [ ${ATF_INDEX} -eq 0 ]; then
        rm -f "${ATF_NODES}"
        _error "No BL31 segments extracted from ${BL31}"
    fi

    cp ${BL32} ${WORKSPACE}/bl32.bin
    cp ${ROOTDIR}/misc/${SOC_L}_spl.dtb ${WORKSPACE}/${DEVICE}.dtb
    cp ${WORKSPACE}/Build/${PLATFORM_NAME}/${RELEASE_TYPE}_${TOOLCHAIN}/FV/BL33_AP_UEFI.Fv ${WORKSPACE}/
    #
    # A mainline U-Boot SPL starts BL33 at the loadable whose os is "u-boot"
    # and appends the device tree after it; it does not know os "EDK2" and
    # would put the device tree after atf-1, on top of atf-2, and enter BL33
    # at its own CONFIG_TEXT_BASE.  Only for that SPL: Rockchip's binary SPL
    # keeps the FIT it was tested with.
    #
    EDK2_OS_SED="s,@EDK2_OS@,os = \"EDK2\";,"
    if [ -n "${IDBLOADER}" ]; then
        EDK2_OS_SED="s,@EDK2_OS@,os = \"u-boot\";,"
    fi

    sed -e "s,@DEVICE@,${DEVICE},g" \
        -e "${EDK2_OS_SED}" \
        -e "s|@ATF_LOADABLES@|${ATF_LOADABLES}|" \
        -e "/@ATF_IMAGES@/r ${ATF_NODES}" \
        -e "/@ATF_IMAGES@/d" \
        ${ROOTDIR}/misc/uefi_${SOC_L}.its > ${SOC_L}_${DEVICE}_EFI.its
    rm -f "${ATF_NODES}"
    #
    # Rockchip's mkimage puts external data 512-byte aligned after the tree
    # but writes data-offset from its 4-byte aligned end, which only
    # Rockchip's SPL accepts.  A mainline SPL reads it 0x7C bytes off and
    # every hash fails, so its FIT is made by a mainline mkimage
    # (MAINLINE_MKIMAGE, default the host's mkimage) and checked below.
    #
    FIT_MKIMAGE="${ROOTDIR}/misc/tools/${MACHINE_TYPE}/mkimage"
    if [ -n "${IDBLOADER}" ]; then
        FIT_MKIMAGE="${MAINLINE_MKIMAGE:-$(command -v mkimage || true)}"
        [ -x "${FIT_MKIMAGE}" ] || _error "No mainline mkimage for the FIT (install u-boot-tools or set MAINLINE_MKIMAGE)"
    fi
    if [ -n "${IDBLOADER}" ]; then
        #
        # Mainline mkimage refuses nvdata, an image without data.  Build
        # without it, 512-byte aligned (-B also pads the tree, and the SPL
        # takes data-offset from the tree's end), then put nvdata back
        # into that padding (misc/fit-nvdata.py).
        #
        python3 ${ROOTDIR}/misc/fit-nvdata.py strip ${SOC_L}_${DEVICE}_EFI.its ${SOC_L}_${DEVICE}_EFI_mainline.its || _error "fit-nvdata.py strip failed"
        "${FIT_MKIMAGE}" -E -B 0x200 -f ${SOC_L}_${DEVICE}_EFI_mainline.its ${DEVICE}_EFI.itb || _error "mkimage failed"
        python3 ${ROOTDIR}/misc/fit-nvdata.py add ${SOC_L}_${DEVICE}_EFI.its ${DEVICE}_EFI.itb || _error "fit-nvdata.py add failed"
    else
        "${FIT_MKIMAGE}" -f ${SOC_L}_${DEVICE}_EFI.its -E ${DEVICE}_EFI.itb || _error "mkimage failed"
    fi

    popd
    echo " => FIT build done"
}

function _pack_image() {
    _build_idblock
    _build_fit

    echo " => Building 8MB NOR FLASH IMAGE"
    cp ${WORKSPACE}/Build/${PLATFORM_NAME}/${RELEASE_TYPE}_${TOOLCHAIN}/FV/NOR_FLASH_IMAGE.fd ${WORKSPACE}/RK3588_NOR_FLASH.img

    # GPT at 0x0, size:0x4400
    dd if=${ROOTDIR}/misc/rk3588_spi_nor_gpt.img of=${WORKSPACE}/RK3588_NOR_FLASH.img
    # idblock at 0x8000
    dd if=${WORKSPACE}/idblock.bin of=${WORKSPACE}/RK3588_NOR_FLASH.img bs=1K seek=32
    # FIT Image at 0x100000
    dd if=${WORKSPACE}/${DEVICE}_EFI.itb of=${WORKSPACE}/RK3588_NOR_FLASH.img bs=1K seek=1024

    #
    # A mainline SPL drops an image whose hash does not match and boots
    # nothing.  Check the FIT in the final image the way it reads it, the
    # entry points it hands to BL31 and BL33, and that nothing it loads
    # lands on the SPL itself: its code at 0 (SPL_TEXT_BASE, SPL_MAX_SIZE)
    # or its malloc, stack and BSS at 0x3c00000..0x3f88000
    # (SPL_STACK_R_ADDR - SPL_STACK_R_MALLOC_SIMPLE_LEN up to
    # SPL_BSS_START_ADDR + SPL_BSS_MAX_SIZE in the rk3588 defconfigs).
    #
    if [ -n "${IDBLOADER}" ]; then
        python3 ${ROOTDIR}/misc/check-fit.py ${WORKSPACE}/RK3588_NOR_FLASH.img 0x100000 \
            --bl31 "${BL31_ENTRY}" --bl33 0x200000 \
            --reserve 0x0:0x40000 --reserve 0x3c00000:0x3f88000 \
            || _error "FIT image hashes do not match the way a mainline SPL reads them"
    fi

    #
    # A second FIT header (FIT_SECOND in configs/<device>.conf), for an SPL
    # that loads a second copy of the firmware when the first FIT does not
    # load.  Only the header: an updater writes the copy of the images
    # before it rewrites the first FIT, so that a power cut leaves one of
    # the two whole.  The image grows to the end of that header; the dd of
    # the FIT above cut it off at the FIT's end.
    #
    if [ -n "${FIT_SECOND}" ]; then
        python3 ${ROOTDIR}/misc/fit-second.py make ${WORKSPACE}/RK3588_NOR_FLASH.img --fit 2048 ${FIT_SECOND} \
            || _error "no second FIT header in the image"
    fi

    #
    # The card that tells an installer on a PC that this firmware can show
    # the storage as a USB disk on request (edk2-extras
    # docs/USB-DISK-AUTO.md).
    #
    if ${USB_DISK} && [ "${DEVICE}" = "tspi-4m" ]; then
        python3 ${ROOTDIR}/edk2-extras/scripts/usb-disk-auto.py stamp --board tspi4m \
            ${WORKSPACE}/RK3588_NOR_FLASH.img || _error "no USB disk card in the image"
    fi

    #
    # What the image holds, not what the options say: UsbDiskModeDxe with the
    # test USB ID must not be given to others. release.yml sets
    # REFUSE_TEST_USB_ID.
    #
    local FV_MAP="${WORKSPACE}/Build/${PLATFORM_NAME}/${RELEASE_TYPE}_${TOOLCHAIN}/FV/FVMAIN.Fv.txt"
    [ -s "${FV_MAP}" ] || _error "${FV_MAP} is missing"
    if ! grep -qi "7996aeaa-3617-45cc-9767-1bd82fc91f74" "${FV_MAP}"; then
        ! ${USB_DISK} || _error "--usb-disk, but UsbDiskModeDxe is not in the image"
        echo " => USB disk mode: not in the image"
    elif grep -q 'PcdUsbDiskProductId|0x0001' "${ROOTDIR}/edk2-rockchip/Silicon/Rockchip/Rockchip.dsc.inc"; then
        echo " => NOT FOR A RELEASE: USB disk mode has the test USB ID 1209:0001" >&2
        [ -z "${REFUSE_TEST_USB_ID}" ] || _error "a release must not have the test USB ID"
    else
        echo " => USB disk mode: in the image"
    fi

    cp ${WORKSPACE}/RK3588_NOR_FLASH.img ${ROOTDIR}/
}

function _build(){
    local DEVICE="${1}"; shift

    #
    # Grab platform parameters
    #
    IDBLOADER=""
    FIT_SECOND=""
    if [ -f "configs/${DEVICE}.conf" ]
    then source "configs/${DEVICE}.conf"
    else _error "Device configuration not found"
    fi
    if [ -f "configs/${SOC}.conf" ]
    then source "configs/${SOC}.conf"
    else _error "SoC configuration not found"
    fi
    typeset -l SOC_L="$SOC"

    rm -f "${OUTDIR}/RK35*_NOR_FLASH.img"

    #
    # Build TF-A
    #
    if ${OPEN_TFA}; then
        apply_patchset "${ROOTDIR}/arm-trusted-firmware-patches" "${ROOTDIR}/arm-trusted-firmware" || exit 1

        pushd arm-trusted-firmware

        if [ ${RELEASE_TYPE} == "DEBUG" ]; then
            DEBUG=1
        else
            DEBUG=0
        fi

        make PLAT=${TFA_PLAT} DEBUG=${DEBUG} all ${TFA_FLAGS}

        popd
    fi

    #
    # Build EDK2
    #
    apply_patchset "${ROOTDIR}/edk2-patches" "${ROOTDIR}/edk2" || exit 1

    #
    # --extras: the drivers of edk2-extras (OSK_ENABLE, ZH_HANS_ENABLE,
    # DEBUG_REPORT_ENABLE, and USB_DISK_ENABLE with --usb-disk) and
    # the setup UI patches of edk2-ui-patches (zh-Hans strings of the stock
    # menus, mouse clicks in the menus, Shut Down on the front page, ...).
    # These patches are applied after, and reset, edk2-patches, so a patch
    # of edk2-patches has a link in edk2-ui-patches as well. Without
    # --extras, an edk2 tree left patched by an earlier --extras build is
    # reset to its pin.
    #
    EXTRAS_EDK2_FLAGS=""
    if ${EXTRAS}; then
        [ -f "${ROOTDIR}/edk2-extras/ExtrasPkg/ExtrasPkg.dec" ] || \
            _error "edk2-extras not found; run: git submodule update --init edk2-extras"
        apply_patchset "${ROOTDIR}/edk2-ui-patches" "${ROOTDIR}/edk2" || exit 1
        EXTRAS_EDK2_FLAGS="-D OSK_ENABLE=TRUE -D ZH_HANS_ENABLE=TRUE -D DEBUG_REPORT_ENABLE=TRUE"
        if ${USB_DISK}; then EXTRAS_EDK2_FLAGS+=" -D USB_DISK_ENABLE=TRUE"; fi
    elif ! ${SKIP_PATCHSETS} && [ -f "${ROOTDIR}/edk2/.patchset_edk2-ui-patches" ]; then
        echo "Removing the edk2-ui-patches from ${ROOTDIR}/edk2"
        git -C "${ROOTDIR}/edk2" reset --hard && git -C "${ROOTDIR}/edk2" clean -xfd || exit 1
    fi
    apply_patchset "${ROOTDIR}/devicetree/mainline/patches" "${ROOTDIR}/devicetree/mainline/upstream" || exit 1

    [ -d "${WORKSPACE}/Conf" ] || mkdir -p "${WORKSPACE}/Conf"

    export GCC_AARCH64_PREFIX="${CROSS_COMPILE}"
    export CLANG38_AARCH64_PREFIX="${CROSS_COMPILE}"
    PACKAGES_PATH="${ROOTDIR}"
    PACKAGES_PATH+=":${ROOTDIR}/devicetree"
    PACKAGES_PATH+=":${ROOTDIR}/edk2"
    PACKAGES_PATH+=":${ROOTDIR}/edk2-non-osi"
    PACKAGES_PATH+=":${ROOTDIR}/edk2-platforms"
    PACKAGES_PATH+=":${ROOTDIR}/edk2-rockchip"
    PACKAGES_PATH+=":${ROOTDIR}/edk2-rockchip-non-osi"
    if ${EXTRAS}; then
        PACKAGES_PATH+=":${ROOTDIR}/edk2-extras"
    fi
    export PACKAGES_PATH

    make -C "${ROOTDIR}/edk2/BaseTools"
    source "${ROOTDIR}/edk2/edksetup.sh" --reconfig

    build \
        -s \
        -n 0 \
        -a AARCH64 \
        -t "${TOOLCHAIN}" \
        -p "${ROOTDIR}/${DSC_FILE}" \
        -b "${RELEASE_TYPE}" \
        -D FIRMWARE_VER="${GIT_COMMIT}" \
        -D NETWORK_ALLOW_HTTP_CONNECTIONS=TRUE \
        -D NETWORK_ISCSI_ENABLE=TRUE \
        -D INCLUDE_TFTP_COMMAND=TRUE \
        --pcd gRockchipTokenSpaceGuid.PcdFitImageFlashAddress=0x100000 \
        ${EXTRAS_EDK2_FLAGS} \
        ${EDK2_FLAGS}

    #
    # Compile final image
    #
    _pack_image

    echo "Build done: RK3588_NOR_FLASH.img"
}

function _clean() { rm --one-file-system --recursive --force "${OUTDIR}"/workspace "${OUTDIR}"/RK3588_*.img; }
function _distclean() { if [ -d .git ]; then git clean -xdf; else _clean; fi; }

#
# Default variables
#
typeset -l DEVICE
typeset -u RELEASE_TYPE
DEVICE=""
RELEASE_TYPE=DEBUG
TOOLCHAIN=GCC
OPEN_TFA=true
TFA_FLAGS=""
EDK2_FLAGS=""
SKIP_PATCHSETS=false
EXTRAS=false
USB_DISK=false
CLEAN=false
DISTCLEAN=false
OUTDIR="${PWD}"

#
# Get options
#
OPTS=$(getopt -o "d:r:t:CDh" -l "device:,release:,toolchain:,open-tfa:,tfa-flags:,edk2-flags:,skip-patchsets,extras,usb-disk,clean,distclean,help" -n build.sh -- "${@}") || _help $?
eval set -- "${OPTS}"
while true; do
    case "${1}" in
        -d|--device) DEVICE="${2}"; shift 2 ;;
        -r|--release) RELEASE_TYPE="${2}"; shift 2 ;;
        -t|--toolchain) TOOLCHAIN="${2}"; shift 2 ;;
        --open-tfa) OPEN_TFA="${2}"; shift 2 ;;
        --tfa-flags) TFA_FLAGS="${2}"; shift 2 ;;
        --edk2-flags) EDK2_FLAGS="${2}"; shift 2 ;;
        --skip-patchsets) SKIP_PATCHSETS=true; shift ;;
        --extras) EXTRAS=true; shift ;;
        --usb-disk) USB_DISK=true; shift ;;
        -C|--clean) CLEAN=true; shift ;;
        -D|--distclean) DISTCLEAN=true; shift ;;
        -h|--help) _help 0; shift ;;
        --) shift; break ;;
        *) break ;;
    esac
done
if [[ -n "${@}" ]]; then
    echo "Invalid additional arguments '${@}'"
    _help 1
fi

if "${DISTCLEAN}"; then _distclean; exit "$?"; fi
if "${CLEAN}"; then _clean; exit "$?"; fi

[ -z "${DEVICE}" ] && _help 1
if ${USB_DISK} && ! ${EXTRAS}; then _error "--usb-disk needs --extras"; fi
[ -f "configs/${DEVICE}.conf" ] || [ "${DEVICE}" == "all" ] || _error "Device configuration not found"

#
# Get machine architecture
#
MACHINE_TYPE=$(uname -m)

# Fix-up possible differences in reported arch
if [ ${MACHINE_TYPE} == 'arm64' ]; then
    MACHINE_TYPE='aarch64'
elif [ ${MACHINE_TYPE} == 'amd64' ]; then
    MACHINE_TYPE='x86_64'
fi

if [ ${MACHINE_TYPE} != 'aarch64' ]; then
    export CROSS_COMPILE="${CROSS_COMPILE:-aarch64-linux-gnu-}"
fi

GIT_COMMIT="$(git describe --tags --always)" || GIT_COMMIT="unknown"
# A build from a tree with uncommitted changes to tracked files says so:
# the commit alone would name code the image does not hold. Submodules that
# a worktree replaces with symlinks (typechange, " T") do not count.
if [ "${GIT_COMMIT}" != "unknown" ] && \
   git status --porcelain --untracked-files=no 2>/dev/null | grep -qv '^ T '; then
    GIT_COMMIT="${GIT_COMMIT}-dirty"
fi
# FIRMWARE_VERSION in the environment names a build whose tag is not there
# yet: the image that is tested on a board is then the one released.
GIT_COMMIT="${FIRMWARE_VERSION:-${GIT_COMMIT}}"

export WORKSPACE="${OUTDIR}/workspace"
[ -d "${WORKSPACE}" ] || mkdir "${WORKSPACE}"

ROOTDIR="$(realpath "$(dirname "$0")")"
cd "${ROOTDIR}" || exit 1

# Exit on first error
set -e

if [ "${DEVICE}" == "all" ]
then
    for i in configs/*.conf; do
        DEV="$(basename "$i" .conf)"
        if [ "${DEV}" != "RK3588" ]
        then
            echo "Building ${DEV}"
            _build "${DEV}"
        fi
    done
else
    _build "${DEVICE}"
fi
