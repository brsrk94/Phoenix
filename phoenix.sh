#!/usr/bin/env bash
# ================================================================
#  Phoenix — One-click launcher for Linux
#  
#  Usage:
#    ./phoenix.sh                  (shows help)
#    ./phoenix.sh server           (start the relay server)
#    ./phoenix.sh create           (create a new room)
#    ./phoenix.sh join <CODE>      (join a room)
# ================================================================

set -e
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$SCRIPT_DIR/build"
DEPS_LIB="$SCRIPT_DIR/deps/usr/lib/x86_64-linux-gnu"
DEPS_INC="$SCRIPT_DIR/deps/usr/include"

# Colours
C="\033[36m"; G="\033[32m"; Y="\033[33m"; R="\033[31m"; D="\033[2m"; B="\033[1m"; X="\033[0m"

banner() {
    echo -e "${B}${C}"
    echo "     _,=\"( _  )\"=,_"
    echo "   _,'    \\_>\\_/    ',_"
    echo "   .7,     {  }     ,\\."
    echo "    '/:,  .m  m.  ,:\\''"
    echo "      ')\",(/  \\),\"('"
    echo "         '{\"!!\"}'"
    echo -e "${X}"
    echo -e "${D}  Phoenix — Anonymous Encrypted Chat${X}"
    echo ""
}

# ---- Check / install dependencies ----
check_deps() {
    local missing=()
    
    # Check if build exists
    if [ ! -f "$BUILD_DIR/phoenix_server" ] || [ ! -f "$BUILD_DIR/phoenix" ]; then
        echo -e "${Y}  [*] First run — building Phoenix...${X}"
        
        # Check for compiler
        if ! command -v g++ &>/dev/null; then
            echo -e "${R}  [!] g++ not found. Installing build-essential...${X}"
            missing+=("build-essential")
        fi
        
        # Check for Boost headers
        if [ ! -d "$DEPS_INC/boost" ] && [ ! -d "/usr/include/boost" ]; then
            echo -e "${R}  [!] Boost headers not found.${X}"
            missing+=("libboost-dev")
        fi
        
        # Check for libsodium
        if [ ! -f "$DEPS_INC/sodium.h" ] && [ ! -f "/usr/include/sodium.h" ]; then
            echo -e "${R}  [!] libsodium-dev not found.${X}"
            missing+=("libsodium-dev")
        fi
        
        if ! ldconfig -p 2>/dev/null | grep -q libsodium && [ ! -f "$DEPS_LIB/libsodium.so" ]; then
            missing+=("libsodium23")
        fi
        
        if [ ${#missing[@]} -gt 0 ]; then
            echo -e "${Y}  [*] Installing: ${missing[*]}${X}"
            sudo apt-get update -qq && sudo apt-get install -y -qq "${missing[@]}"
        fi
        
        echo -e "${Y}  [*] Compiling...${X}"
        mkdir -p "$BUILD_DIR"
        cd "$SCRIPT_DIR"
        make -s all
        echo -e "${G}  [✓] Build complete!${X}"
        echo ""
    fi
}

# ---- Determine IP for LAN ----
get_lan_ip() {
    hostname -I 2>/dev/null | awk '{print $1}'
}

# ---- Main ----
export LD_LIBRARY_PATH="$DEPS_LIB:${LD_LIBRARY_PATH:-}"

case "${1:-}" in
    server)
        banner
        check_deps
        LAN_IP=$(get_lan_ip)
        PORT="${2:-9090}"
        echo -e "${G}  [✓] Starting server on port ${PORT}${X}"
        echo -e "${Y}  [*] LAN IP: ${B}${LAN_IP}${X}"
        echo -e "${D}  [*] Other devices on the same WiFi can connect using:${X}"
        echo -e "${B}${Y}      phoenix join <CODE> ${LAN_IP} ${PORT}${X}"
        echo ""
        exec "$BUILD_DIR/phoenix_server" "$PORT"
        ;;
    create)
        banner
        check_deps
        HOST="${2:-127.0.0.1}"
        PORT="${3:-9090}"
        exec "$BUILD_DIR/phoenix" create "$HOST" "$PORT"
        ;;
    join)
        banner
        if [ -z "${2:-}" ]; then
            echo -e "${R}  [!] Room code required!${X}"
            echo -e "  Usage: ./phoenix.sh join <CODE> [host] [port]"
            echo ""
            exit 1
        fi
        check_deps
        CODE="$2"
        HOST="${3:-127.0.0.1}"
        PORT="${4:-9090}"
        exec "$BUILD_DIR/phoenix" join "$CODE" "$HOST" "$PORT"
        ;;
    *)
        banner
        echo "  Usage:"
        echo -e "    ${B}./phoenix.sh server${X}              Start the relay server"
        echo -e "    ${B}./phoenix.sh create${X}              Create a new chat room"
        echo -e "    ${B}./phoenix.sh join <CODE>${X}          Join an existing room"
        echo ""
        echo "  Network options:"
        echo -e "    ${B}./phoenix.sh create <host> <port>${X}"
        echo -e "    ${B}./phoenix.sh join <CODE> <host> <port>${X}"
        echo ""
        echo -e "  Defaults: host=127.0.0.1, port=9090"
        echo ""
        ;;
esac
