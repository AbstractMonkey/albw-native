# Update check and one-click update of the AppImage (docs/specs/SPEC-update-flow.md 5.1, 5.4). Sourced by
# AppRun (tools/make_appimage.sh copies it next to AppRun) and by tools/tests/appimage_update_test.sh; it
# defines functions only, so sourcing it twice is harmless.
#
# Check: on every launch (at most once a minute, longer after an error: the same rule as
# native/platform/update_ui.h albw_upd_due) a detached background job asks GitHub for the latest release
# and leaves the answer in <config>/update.cache (+ update.release.json, the release's JSON, from which the
# game reads the AppImage's SHA-256). The game itself never goes online. Off with ALBW_NO_UPDATE_CHECK=1 or
# "update_check 0" in layout.cfg (in game: Esc > Support > Auto check for updates).
#
# Install: when the player confirms "Update to vX now", the game writes a request file and exits with 42.
# AppRun then downloads ALBW-native-vX-x86_64.AppImage next to the running one, checks its size, SHA-256
# and AppImage header, keeps the old file as <name>.backup, renames the new file into place, starts it and
# waits for it to draw its first frame; if it does not, the old file is put back and started.

UPD_REPO=spacestate1/albw-native
UPD_VER_RE='^[vV]?((0|[1-9][0-9]{0,8})(\.(0|[1-9][0-9]{0,8})){0,3})(-([0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*))?(\+[0-9A-Za-z.-]+)?$'
UPD_REL_RE='^https://github\.com/spacestate1/albw-native/releases/[A-Za-z0-9._~/%?=&+#:-]*$'
UPD_MIN_INTERVAL=60      # update_ui.h ALBW_UPD_MIN_INTERVAL
UPD_BACKOFF_RATE=3600    # ALBW_UPD_BACKOFF_RATE: after 403 / 429
UPD_BACKOFF_ERR=600      # ALBW_UPD_BACKOFF_ERR: after any other error answer
UPD_AI_MAX=268435456     # ALBW_UPD_AI_MAX_BYTES
: "${UPD_BOOT_TIMEOUT:=60}"

# ------------------------------------------------------------------ versions (update_ui.h albw_upd_compare)
upd_ver_parse() {   # $1 -> UPD_VN (4 numbers), UPD_VPRE; 1 = not a version
    local LC_ALL=C s=$1 i
    (( ${#s} > 0 && ${#s} < 64 )) || return 1
    [[ $s =~ $UPD_VER_RE ]] || return 1
    UPD_VPRE=${BASH_REMATCH[6]}
    IFS=. read -ra UPD_VN <<< "${BASH_REMATCH[1]}"
    for ((i = ${#UPD_VN[@]}; i < 4; i++)); do UPD_VN[i]=0; done
}
upd_pre_cmp() {   # semver precedence of two non-empty pre-release strings: prints -1 / 0 / 1
    local LC_ALL=C a b x y nx ny i
    IFS=. read -ra a <<< "$1"
    IFS=. read -ra b <<< "$2"
    for ((i = 0; ; i++)); do
        if (( i >= ${#a[@]} && i >= ${#b[@]} )); then echo 0; return; fi
        if (( i >= ${#a[@]} )); then echo -1; return; fi
        if (( i >= ${#b[@]} )); then echo 1; return; fi
        x=${a[i]} y=${b[i]} nx=0 ny=0
        [[ $x =~ ^[0-9]+$ ]] && nx=1
        [[ $y =~ ^[0-9]+$ ]] && ny=1
        if (( nx && ny )); then   # numeric: by value, any length
            while [[ ${#x} -gt 1 && $x == 0* ]]; do x=${x#0}; done
            while [[ ${#y} -gt 1 && $y == 0* ]]; do y=${y#0}; done
            if (( ${#x} != ${#y} )); then (( ${#x} < ${#y} )) && echo -1 || echo 1; return; fi
        elif (( nx != ny )); then   # numeric identifiers sort below alphanumeric ones
            (( nx )) && echo -1 || echo 1; return
        fi
        if [[ $x < $y ]]; then echo -1; return; fi
        if [[ $x > $y ]]; then echo 1; return; fi
    done
}
upd_ver_cmp() {   # prints -1 / 0 / 1 (a < = > b), or 2 when either is not a version
    local an ap i
    upd_ver_parse "$1" || { echo 2; return; }
    an=("${UPD_VN[@]}") ap=$UPD_VPRE
    upd_ver_parse "$2" || { echo 2; return; }
    for i in 0 1 2 3; do
        if (( an[i] != UPD_VN[i] )); then (( an[i] < UPD_VN[i] )) && echo -1 || echo 1; return; fi
    done
    if [[ -z $ap || -z $UPD_VPRE ]]; then
        if [[ -n $ap ]]; then echo -1; elif [[ -n $UPD_VPRE ]]; then echo 1; else echo 0; fi
        return
    fi
    upd_pre_cmp "$ap" "$UPD_VPRE"
}

# ------------------------------------------------------------------ the check
upd_cfg_dir() {   # the config folder the game will use (runtime/entry.c albw_portable_dirs, layout.c)
    local pd=""
    [[ -n ${APPIMAGE:-} ]] && pd="$(dirname "$APPIMAGE")/albw-data"
    if [[ -n ${ALBW_DATA_DIR:-} ]]; then printf '%s\n' "$ALBW_DATA_DIR/config/albw-port"
    elif [[ -n $pd && -d $pd ]]; then printf '%s\n' "$pd/config/albw-port"
    else printf '%s\n' "${XDG_CONFIG_HOME:-$HOME/.config}/albw-port"; fi
}
upd_enabled() {   # $1 = layout.cfg: "update_check 0" / "off" turns it off (the last such line wins)
    local on=1 k v _
    [[ -r $1 ]] || return 0
    while read -r k v _ || [[ -n $k ]]; do
        [[ $k == update_check ]] || continue
        v=${v%%#*}; v=${v%$'\r'}
        case $v in 0|off) on=0 ;; 1|on) on=1 ;; esac
    done < "$1"
    [[ $on == 1 ]]
}
upd_env_off() {   # ALBW_NO_UPDATE_CHECK set to anything but "" or 0 (update_ui.h albw_upd_env_off)
    [[ -n ${ALBW_NO_UPDATE_CHECK:-} && ${ALBW_NO_UPDATE_CHECK} != 0 ]]
}
upd_read_cache() {   # $1 = cache file -> U_LAST U_ETAG U_LVER U_URL U_CVER U_RETRY (checks of albw_upd_cache_line)
    local LC_ALL=C line k v
    U_LAST="" U_ETAG="" U_LVER="" U_URL="" U_CVER="" U_RETRY=""
    [[ -f $1 && $(wc -c < "$1") -le 4096 ]] || return 0
    while IFS= read -r line || [[ -n $line ]]; do
        line=${line%$'\r'}
        (( ${#line} < 512 )) || continue
        [[ $line == *=* && $line != \#* ]] || continue
        k=${line%%=*} v=${line#*=}
        [[ $v =~ ^[[:print:]]*$ ]] || continue
        case $k in
            last_check_epoch) [[ $v =~ ^(0|[1-9][0-9]{0,11})$ ]] && U_LAST=$v ;;
            retry_after_epoch) [[ $v =~ ^(0|[1-9][0-9]{0,11})$ ]] && U_RETRY=$v ;;
            etag) (( ${#v} < 200 )) && U_ETAG=$v ;;
            latest_ver) [[ ${#v} -lt 64 && $v =~ $UPD_VER_RE ]] && U_LVER=$v ;;
            release_url) [[ ${#v} -lt 300 && $v =~ $UPD_REL_RE && $v != *..* ]] && U_URL=$v ;;
            checked_ver) (( ${#v} < 64 )) && U_CVER=$v ;;
        esac
    done < "$1"
}
upd_due() {   # $1 = now, $2 = running version, cache fields in U_*: 0 = ask GitHub now (albw_upd_due)
    local now=$1 last=${U_LAST:-0} retry=${U_RETRY:-0}
    last=$((10#$last)) retry=$((10#$retry))
    (( last == 0 )) && return 0
    [[ ${U_CVER:-} == "${2:-}" ]] || return 0
    (( retry > now && retry - now <= UPD_BACKOFF_RATE )) && return 1
    (( now >= last && now - last < UPD_MIN_INTERVAL )) && return 1
    return 0
}
upd_json_tag() {   # the release's tag_name from a saved release JSON (empty if none / unreadable)
    [[ -f $1 ]] || return 0
    tr -d '\r\n' < "$1" | grep -o '"tag_name"[[:space:]]*:[[:space:]]*"[^"\\]*"' | head -n 1 | sed 's/.*:[[:space:]]*"//;s/"$//'
}
upd_api_get() {   # $1 = header file, $2 = body file, $3 = running version, $4 = If-None-Match or "": prints the status
    local api="https://api.github.com/repos/$UPD_REPO/releases/latest" status rc inm=()
    if command -v curl >/dev/null; then
        [[ -n ${4:-} ]] && inm=(-H "If-None-Match: $4")
        # -q first: no ~/.curlrc (an "insecure" there would turn certificate checks off)
        status=$(curl -q -sS --proto =https --max-redirs 0 --connect-timeout 3 --max-time 5 \
                 --max-filesize 524288 -A "albw-native/${3:-unknown}" -H 'Accept: application/vnd.github+json' \
                 -H 'X-GitHub-Api-Version: 2022-11-28' "${inm[@]}" -D "$1" -o "$2" -w '%{http_code}' "$api" 2>/dev/null) || return 1
        printf '%s\n' "$status"
    elif command -v wget >/dev/null; then
        local to=()
        command -v timeout >/dev/null && to=(timeout 6)
        [[ -n ${4:-} ]] && inm=(--header="If-None-Match: $4")
        "${to[@]}" env WGETRC=/dev/null SYSTEM_WGETRC=/dev/null wget -q -S -T 3 -t 1 --max-redirect=0 --https-only \
            -U "albw-native/${3:-unknown}" \
            --header='Accept: application/vnd.github+json' --header='X-GitHub-Api-Version: 2022-11-28' "${inm[@]}" \
            -O - "$api" 2> "$1" | head -c 524289 > "$2"
        rc=${PIPESTATUS[0]}
        status=$(grep -E '^[[:space:]]*HTTP/[0-9.]+ [0-9]{3}' "$1" | tail -n 1 | sed -E 's/^[[:space:]]*HTTP\/[0-9.]+ ([0-9]{3}).*/\1/')
        [[ $status =~ ^[1-5][0-9][0-9]$ ]] || return 1
        (( rc == 0 || (rc == 8 && status != 200) )) || return 1
        printf '%s\n' "$status"
    else
        return 1
    fi
}
upd_check() {   # $1 = config folder, $2 = running version[, $3 = now]; AppRun runs it in the background
    local hdr body
    hdr=$(mktemp) || return 0
    body=$(mktemp) || { rm -f "$hdr"; return 0; }
    upd_check_with "$1" "$2" "${3:-}" "$hdr" "$body"
    rm -f "$hdr" "$body"
    return 0
}
upd_check_with() {   # upd_check's work; $4 / $5 = temporary header / body files
    local LC_ALL=C dir=$1 ver=$2 now=${3:-} hdr=$4 body=$5
    local cache="$1/update.cache" json="$1/update.release.json"
    local status new_etag="" tag rurl sz jtail inm="" retry="" save_json=0 drop_json=0 tmp
    # a version the cache cannot hold is stored and compared as "", as albw_upd_apply_response does
    [[ ${#ver} -lt 64 && $ver =~ ^[[:print:]]*$ ]] || ver=""
    upd_read_cache "$cache"
    [[ -n $now ]] || now=$(date +%s) || return
    [[ $now =~ ^[0-9]+$ ]] || return
    now=$((10#$now))
    upd_due "$now" "$ver" || return
    # conditional only when the saved JSON belongs to the cached release: a lost or stale JSON is fetched
    # again instead of being pinned by 304s (SPEC 5.4.2)
    if [[ -n $U_ETAG && $U_CVER == "$ver" && -n $U_LVER && $(upd_json_tag "$json") == "$U_LVER" ]]; then inm=$U_ETAG; fi
    status=$(upd_api_get "$hdr" "$body" "$ver" "$inm") || return
    [[ $status =~ ^[1-5][0-9][0-9]$ ]] || return   # no answer: try again next start
    new_etag=$(grep -i '^[[:space:]]*etag:' "$hdr" | tail -n 1 | cut -d: -f2- | tr -d '\r' | sed 's/^[[:space:]]*//;s/[[:space:]]*$//')
    [[ ${#new_etag} -lt 200 && $new_etag =~ ^[[:print:]]*$ ]] || new_etag=""
    U_LAST=$now U_CVER=$ver
    if [[ $status == 200 ]]; then   # same rules as update_ui.h albw_upd_apply_response
        sz=$(wc -c < "$body")
        tag="" rurl=""
        jtail=$(tr -d ' \t\r\n' < "$body" | tail -c 1)
        if (( sz <= 524288 )) && [[ $jtail == "}" ]]; then
            # only the release object has tag_name / prerelease / draft; html_url: the first one under .../releases/
            tag=$(upd_json_tag "$body")
            rurl=$(tr -d '\r\n' < "$body" | grep -o '"html_url"[[:space:]]*:[[:space:]]*"[^"\\]*"' | sed 's/.*:[[:space:]]*"//;s/"$//' \
                   | grep -E "$UPD_REL_RE" | grep -v '\.\.' | head -n 1)
            tr -d '\r\n' < "$body" | grep -Eq '"(prerelease|draft)"[[:space:]]*:[[:space:]]*true' && tag=""
        fi
        if [[ -n $tag && ${#tag} -lt 64 && $tag =~ $UPD_VER_RE ]]; then
            U_LVER=$tag U_ETAG=$new_etag save_json=1
            if [[ -n $rurl && ${#rurl} -lt 300 ]]; then U_URL=$rurl; else U_URL="https://github.com/$UPD_REPO/releases/latest"; fi
        else
            U_ETAG="" drop_json=1   # pre-release, draft or unreadable: the release fields stay, ask in full next time
        fi
    elif [[ $status != 304 ]]; then   # 403 / 429 rate limit, 404, 5xx: fields kept, ask again after a back-off
        if [[ $status == 403 || $status == 429 ]]; then retry=$((now + UPD_BACKOFF_RATE)); else retry=$((now + UPD_BACKOFF_ERR)); fi
    fi
    mkdir -p "$dir" || return
    # temporary files are fresh names made by mktemp (never an existing file or a link planted there), moved
    # into place; the JSON before the cache: the game re-reads the JSON when it sees the cache change
    if (( save_json )) && tmp=$(mktemp -- "$dir/.upd.tmp.XXXXXX"); then
        cat -- "$body" > "$tmp" && mv -f -- "$tmp" "$json" || rm -f -- "$tmp"
    fi
    if (( drop_json )); then rm -f "$json"; fi
    tmp=$(mktemp -- "$dir/.upd.tmp.XXXXXX") || return
    {
        printf '# albw-native update check (written by the launcher, read by the game)\n'
        printf 'last_check_epoch=%s\n' "$U_LAST"
        [[ -n $U_ETAG ]] && printf 'etag=%s\n' "$U_ETAG"
        [[ -n $U_LVER ]] && printf 'latest_ver=%s\n' "$U_LVER"
        [[ -n $U_URL ]] && printf 'release_url=%s\n' "$U_URL"
        [[ -n $U_CVER ]] && printf 'checked_ver=%s\n' "$U_CVER"
        if [[ -n $retry ]]; then printf 'retry_after_epoch=%s\n' "$retry"; fi
    } > "$tmp" && mv -f -- "$tmp" "$cache" || rm -f -- "$tmp"
}

# ------------------------------------------------------------------ the install
upd_sha256_stdin() {
    if command -v sha256sum >/dev/null; then sha256sum | cut -d' ' -f1
    else shasum -a 256 | cut -d' ' -f1; fi
}
upd_sha256() { upd_sha256_stdin < "$1"; }
upd_file_id() { stat -L -c '%d:%i' -- "$1" 2>/dev/null; }
upd_token() { od -An -tx1 -N16 /dev/urandom | tr -d ' \n'; }
upd_asset_url() { printf 'https://github.com/%s/releases/download/%s/ALBW-native-%s-x86_64.AppImage\n' "$UPD_REPO" "$1" "$1"; }

upd_install_possible() {   # 0 = the game may offer "Update to vX now" (SPEC 5.4.3)
    local t
    [[ -n ${APPIMAGE:-} && $APPIMAGE == /* ]] || return 1
    t=$(readlink -f -- "$APPIMAGE" 2>/dev/null) || return 1
    [[ -f $t && ! -d $t && -w $(dirname -- "$t") ]] || return 1
    command -v curl >/dev/null || command -v wget >/dev/null || return 1
    command -v sha256sum >/dev/null || command -v shasum >/dev/null || return 1
    command -v stat >/dev/null && command -v mktemp >/dev/null
}

upd_req_parse() {   # $1 = request file, $2 = token, $3 = running version -> R_VER R_SHA R_SIZE
    # 0 = a valid request; 2 = no request or a wrong token (not the game's); 1 = the game's, but unusable (UPD_ERR)
    local LC_ALL=C txt line first=1 k v
    R_VER="" R_SHA="" R_SIZE="" UPD_ERR=""
    [[ -f $1 && ! -L $1 ]] || return 2
    txt=$(head -c 1024 -- "$1" 2>/dev/null)
    rm -f -- "$1"   # read once
    [[ -n ${2:-} ]] || return 2
    while IFS= read -r line; do
        if (( first )); then first=0; [[ $line == "$2" ]] || return 2; continue; fi
        [[ -z $line ]] && continue
        k=${line%%=*} v=${line#*=}
        case $k in
            ver) [[ -z $R_VER ]] || { UPD_ERR="bad request"; return 1; }; R_VER=$v ;;
            sha256) [[ -z $R_SHA ]] || { UPD_ERR="bad request"; return 1; }; R_SHA=$v ;;
            size) [[ -z $R_SIZE ]] || { UPD_ERR="bad request"; return 1; }; R_SIZE=$v ;;
            *) UPD_ERR="bad request"; return 1 ;;
        esac
    done <<< "$txt"
    (( first == 0 )) || return 2
    if ! [[ $R_VER =~ $UPD_VER_RE ]] || [[ $(upd_ver_cmp "$R_VER" "${3:-}") != 1 ]]; then
        UPD_ERR="${R_VER:-no version} is not newer than ${3:-this build}"; return 1
    fi
    [[ $R_SHA =~ ^[0-9a-f]{64}$ ]] || { UPD_ERR="bad SHA-256 in the request"; return 1; }
    [[ $R_SIZE =~ ^[1-9][0-9]{0,9}$ ]] && (( R_SIZE <= UPD_AI_MAX )) || { UPD_ERR="bad size in the request"; return 1; }
    return 0
}

upd_gui_ok() {   # a progress dialog is possible (not in Steam Game Mode: it would hide behind gamescope)
    command -v zenity >/dev/null && [[ ${GAMESCOPE:-0} != 1 && -n ${DISPLAY:-}${WAYLAND_DISPLAY:-} ]]
}
upd_fetch_now() {   # $1 = URL, $2 = output file, $3 = expected size: the download itself
    local to=()
    if command -v curl >/dev/null; then
        # -q first: no ~/.curlrc; --max-filesize stops a larger answer
        curl -q -sS --proto =https --proto-redir =https -fL --max-redirs 5 --connect-timeout 10 --speed-limit 1 \
            --speed-time 30 --max-time 900 --max-filesize "$3" -A "albw-native/${ALBW_VERSION:-unknown}" \
            -o "$2" "$1" </dev/null
    elif command -v wget >/dev/null; then
        # no ~/.wgetrc or /etc/wgetrc; wget has no size limit, so the stream is cut one byte past the size
        # (the exact-size check then refuses it) instead of filling the disk
        command -v timeout >/dev/null && to=(timeout 900)
        "${to[@]}" env WGETRC=/dev/null SYSTEM_WGETRC=/dev/null wget -q -T 30 -t 1 --max-redirect=5 \
            -U "albw-native/${ALBW_VERSION:-unknown}" -O - "$1" </dev/null | head -c $(( $3 + 1 )) > "$2"
        [[ ${PIPESTATUS[0]} == 0 ]]
    else
        return 1
    fi
}
upd_fetch() {   # $1 = URL, $2 = output file, $3 = expected size: 0 = downloaded
    local p zrc
    if ! upd_gui_ok; then upd_fetch_now "$@"; return; fi
    upd_fetch_now "$@" &
    p=$!
    # pulsating dialog; Cancel (zenity exits 1) stops the download
    ( while kill -0 "$p" 2>/dev/null; do echo "# Downloading ${UPD_VER_LABEL:-the update}..." 2>/dev/null || exit; sleep 1; done; echo 100 ) 2>/dev/null |
        zenity --progress --pulsate --auto-close --title="ALBW update" \
               --text="Downloading ${UPD_VER_LABEL:-the update}..." 2>/dev/null
    zrc=${PIPESTATUS[1]}
    if [[ $zrc != 0 ]] && kill -0 "$p" 2>/dev/null; then
        pkill -TERM -P "$p" 2>/dev/null   # curl / wget, children of the background job
        kill -TERM "$p" 2>/dev/null
        wait "$p" 2>/dev/null
        return 1
    fi
    wait "$p"
}
upd_magic_ok() {   # an ELF file with the type-2 AppImage magic ("AI" 0x02 at offset 8)
    local h
    h=$(od -An -tx1 -N11 -- "$1" 2>/dev/null | tr -d ' \n')
    [[ $h == 7f454c46????????414902 ]]
}
upd_verify() {   # $1 = file, $2 = SHA-256, $3 = size: 0 = it is the release's AppImage (else UPD_ERR)
    local sz
    sz=$(wc -c < "$1" 2>/dev/null) || { UPD_ERR="the download is missing"; return 1; }
    [[ $sz == "$3" ]] || { UPD_ERR="the download has the wrong size ($sz bytes, expected $3)"; return 1; }
    [[ $(upd_sha256 "$1") == "$2" ]] || { UPD_ERR="the download's SHA-256 does not match the release"; return 1; }
    upd_magic_ok "$1" || { UPD_ERR="the download is not an AppImage"; return 1; }
}
upd_mv() {   # rename $1 to $2, replacing a file or a link at $2 without following it
    mv -fT -- "$1" "$2" 2>/dev/null && return 0
    [[ -d $2 ]] && return 1   # an mv without -T would move into a directory (or a link to one)
    mv -f -- "$1" "$2"
}
upd_rollback_mv() { upd_mv "$1" "$2"; }

upd_save_env() {   # AppRun calls this first: the environment the next AppRun must see, and the file it runs from
    local n
    UPD_ENV_UNSET=() UPD_ENV_SET=()
    for n in LD_LIBRARY_PATH LD_PRELOAD SDL_VIDEO_DRIVER SDL_VIDEODRIVER ALBW_ROM ALBW_VERSION ALBW_LOG_FILE \
             ALBW_CAN_SELF_UPDATE ALBW_UPD_REQ_TOKEN ALBW_UPD_REQ_FILE ALBW_UPDATE_STATUS ALBW_UPD_BOOT_TOKEN \
             ALBW_UPD_BOOT_MARKER; do
        if [[ -n ${!n+x} ]]; then UPD_ENV_SET+=("$n=${!n}"); else UPD_ENV_UNSET+=(-u "$n"); fi
    done
    # the installed file's identity now, before anything (the ROM dialog) can wait: a copy that waited while
    # another copy updated the file must not take the new file for its own (upd_install_file checks it)
    UPD_TARGET="" UPD_START_ID=""
    if [[ -n ${APPIMAGE:-} && $APPIMAGE == /* ]] && UPD_TARGET=$(readlink -f -- "$APPIMAGE" 2>/dev/null) &&
       [[ -f $UPD_TARGET ]]; then
        UPD_START_ID=$(upd_file_id "$UPD_TARGET")
    fi
    [[ -n $UPD_START_ID ]] || UPD_TARGET=""
    return 0
}
upd_env_cmd() {   # -> UPD_ENVCMD: an env(1) prefix with the saved environment, minus the AppImage runtime's own.
    # Every -u before the first assignment: GNU env takes anything after an assignment as the command.
    UPD_ENVCMD=(env -u APPDIR -u APPIMAGE -u ARGV0 -u OWD "${UPD_ENV_UNSET[@]+"${UPD_ENV_UNSET[@]}"}"
                "${UPD_ENV_SET[@]+"${UPD_ENV_SET[@]}"}")
}

upd_lock() {   # $1 = lock file: 0 = held (fd 9) until upd_unlock
    [[ -L $1 ]] && return 1
    if command -v flock >/dev/null; then
        exec 9>>"$1" || return 1
        flock -n 9 && return 0
        exec 9>&-
        return 1
    fi
    # no flock: a folder, with the owner's pid; one whose owner is gone (killed, power loss) is taken over
    local d="$1.d" p
    if ! mkdir -- "$d" 2>/dev/null; then
        p=$(cat -- "$d/pid" 2>/dev/null) && [[ $p =~ ^[0-9]+$ ]] || return 1
        if kill -0 "$p" 2>/dev/null || [[ -d /proc/$p ]]; then return 1; fi
        rm -rf -- "$d" && mkdir -- "$d" 2>/dev/null || return 1
    fi
    echo "$BASHPID" > "$d/pid"
    UPD_LOCKDIR=$d
}
upd_unlock() {
    exec 9>&-   # (closing a descriptor that is not open is no error; nothing else redirected)
    [[ -n ${UPD_LOCKDIR:-} ]] && rm -rf -- "$UPD_LOCKDIR"
    UPD_LOCKDIR=""
}
upd_stop_child() {   # $1 = pid: its process group (setsid) or itself, TERM then KILL
    kill -TERM -- "-$1" 2>/dev/null || kill -TERM "$1" 2>/dev/null
    sleep 1
    kill -KILL -- "-$1" 2>/dev/null || kill -KILL "$1" 2>/dev/null
    wait "$1" 2>/dev/null
}
upd_on_signal() {   # INT / TERM / HUP while installing: stop the trial, put the old file back, clean up, exit $1
    trap - INT TERM HUP
    [[ -n ${UPD_CHILD:-} ]] && upd_stop_child "$UPD_CHILD"
    [[ -n ${UPD_SWAPPED:-} ]] && upd_rollback_mv "$UPD_SWAPPED.backup" "$UPD_SWAPPED"
    [[ -n ${UPD_STAGE:-} ]] && rm -rf -- "$UPD_STAGE"
    [[ -n ${UPD_MDIR:-} ]] && rm -rf -- "$UPD_MDIR"
    upd_unlock
    [[ -n ${UPD_REQDIR:-} ]] && rm -rf -- "$UPD_REQDIR"
    exit "$1"
}

upd_supervise() {   # $1 = T, $2 = new version, $3 = token, $4 = marker: 0 = confirmed (UPD_CHILD set), 1 = not
    local pid rc line waited=0 limit=$((UPD_BOOT_TIMEOUT * 5)) ss=()
    command -v setsid >/dev/null && ss=(setsid)   # its own process group, so a hung start can be stopped whole
    upd_env_cmd
    "${UPD_ENVCMD[@]}" ALBW_UPD_BOOT_TOKEN="$3" ALBW_UPD_BOOT_MARKER="$4" ALBW_UPDATE_STATUS="Updated to $2" \
        "${ss[@]}" "$1" "${UPD_ORIG_ARGS[@]+"${UPD_ORIG_ARGS[@]}"}" 9>&- &
    pid=$!
    UPD_CHILD=$pid
    while :; do
        if [[ -f $4 ]] && IFS= read -r line < "$4" && [[ $line == "$3" ]]; then return 0; fi
        if ! kill -0 "$pid" 2>/dev/null; then
            wait "$pid" 2>/dev/null
            rc=$?
            if [[ $rc == 0 && -f $4 ]] && IFS= read -r line < "$4" && [[ $line == "$3" ]]; then UPD_CHILD_RC=0; UPD_CHILD=""; return 0; fi
            UPD_ERR="v${2#v} failed to start (exit $rc)"
            UPD_CHILD=""
            return 1
        fi
        if (( waited >= limit )); then
            UPD_ERR="v${2#v} failed to start (no picture after ${UPD_BOOT_TIMEOUT} s)"
            upd_stop_child "$pid"
            UPD_CHILD=""
            return 1
        fi
        sleep 0.2
        waited=$((waited + 1))
    done
}

# $1 = T (the installed AppImage, resolved), $2 = version, $3 = SHA-256, $4 = size, $5 = running version.
# Sets UPD_OUTCOME: kept (nothing changed; UPD_ERR says why), new (the new version runs: UPD_CHILD is its pid
# or UPD_CHILD_RC its exit code), restored (it did not start; the old file is back), stuck (it did not start
# and the old file could not be put back: UPD_ERR names the backup).
upd_install_file() {
    UPD_OUTCOME=kept UPD_ERR="" UPD_CHILD="" UPD_CHILD_RC="" UPD_STAGE="" UPD_SWAPPED="" UPD_MDIR=""
    upd_install_steps "$@"
    trap - INT TERM HUP
    [[ -n $UPD_STAGE ]] && rm -rf -- "$UPD_STAGE"
    [[ -n $UPD_MDIR ]] && rm -rf -- "$UPD_MDIR"
    UPD_STAGE="" UPD_SWAPPED="" UPD_MDIR=""
    upd_unlock
}
upd_install_steps() {
    local T=$1 ver=$2 sha=$3 size=$4 D lockf tok
    D=$(dirname -- "$T")
    if [[ ! -f $T || -L $T ]]; then UPD_ERR="$T is not a file"; return; fi
    if [[ ! -w $D ]]; then UPD_ERR="the folder $D can't be written"; return; fi
    lockf="$D/.$(basename -- "$T").update-lock"
    if ! upd_lock "$lockf"; then UPD_ERR="another update is in progress"; return; fi
    # from here a signal (the launcher closed, Ctrl+C) cleans up, and after the swap puts the old file back
    trap 'upd_on_signal 130' INT
    trap 'upd_on_signal 143' TERM
    trap 'upd_on_signal 129' HUP
    # under the lock: still the file this AppRun started from (another copy may have updated it meanwhile)
    if [[ -z ${UPD_START_ID:-} || $(upd_file_id "$T") != "$UPD_START_ID" ]]; then
        UPD_ERR="$T was replaced while the game ran"; return
    fi
    # a fresh private folder next to T (same filesystem: the final rename is atomic); a planted T.new or
    # T.backup link can't redirect a write into it
    if ! UPD_STAGE=$(mktemp -d -- "$D/.albw-update.XXXXXX" 2>/dev/null); then
        UPD_STAGE=""; UPD_ERR="the folder $D can't be written"; return
    fi
    chmod 700 "$UPD_STAGE"
    UPD_VER_LABEL=$ver
    if ! upd_fetch "$(upd_asset_url "$ver")" "$UPD_STAGE/new" "$size"; then UPD_ERR="the download of $ver failed"; return; fi
    upd_verify "$UPD_STAGE/new" "$sha" "$size" || return
    chmod 755 "$UPD_STAGE/new"
    # the backup: made inside the staging folder, then renamed over any stale T.backup (link included, never
    # followed)
    if ! { ln -- "$T" "$UPD_STAGE/backup" 2>/dev/null || cp -p -- "$T" "$UPD_STAGE/backup"; } ||
       ! upd_mv "$UPD_STAGE/backup" "$T.backup"; then
        UPD_ERR="could not keep a backup of $T"; return
    fi
    UPD_SWAPPED=$T   # (T.backup is the old file: putting it back is right even if the rename below fails)
    if ! upd_mv "$UPD_STAGE/new" "$T"; then UPD_SWAPPED=""; UPD_ERR="could not replace $T"; return; fi
    rm -rf -- "$UPD_STAGE"
    UPD_STAGE=""
    UPD_MDIR=$(mktemp -d) || UPD_MDIR=""
    tok=$(upd_token)
    if [[ -n $UPD_MDIR ]] && upd_supervise "$T" "$ver" "$tok" "$UPD_MDIR/boot"; then
        UPD_SWAPPED=""
        UPD_OUTCOME=new
        return
    fi
    [[ -n $UPD_MDIR ]] || UPD_ERR="no temporary folder for the start check"
    UPD_SWAPPED=""
    if upd_rollback_mv "$T.backup" "$T" && [[ $(upd_file_id "$T") != "" ]]; then
        UPD_OUTCOME=restored
    else
        UPD_OUTCOME=stuck
        UPD_ERR="$UPD_ERR, and the old version could not be put back: copy $T.backup to $T"
    fi
}
