#!/bin/sh
# Compila o LeviShader.so e empacota o .levipack (Termux ou Linux com NDK r29)
# Uso:  sh build.sh      (usa $NDK ou $ANDROID_NDK_HOME; precisa de: zip, e do SDK em $SDK ou ~/preloader-android)
#   SDK:  git clone --depth 1 https://github.com/LiteLDev/preloader-android ~/preloader-android
set -e
NDK="${NDK:-$ANDROID_NDK_HOME}"
: "${NDK:?defina NDK ou ANDROID_NDK_HOME apontando para o android-ndk-r29}"
SDK="${SDK:-$HOME/preloader-android}"
if [ ! -f "$SDK/include/pl/ModMenu.hpp" ]; then
  echo "SDK nao encontrado em $SDK"
  echo "rode: git clone --depth 1 https://github.com/LiteLDev/preloader-android $HOME/preloader-android"
  exit 1
fi
API=24
HOST=$(ls "$NDK/toolchains/llvm/prebuilt" | head -n1)
TC="$NDK/toolchains/llvm/prebuilt/$HOST"
BIN="$TC/bin"
if [ -n "$CXX" ]; then
  :
elif [ -x "$BIN/aarch64-linux-android${API}-clang++" ]; then
  CXX="$BIN/aarch64-linux-android${API}-clang++"
elif [ -x "$BIN/clang++" ]; then
  CXX="$BIN/clang++ --target=aarch64-linux-android${API} --sysroot=$TC/sysroot"
else
  echo "clang++ nao encontrado em $BIN"; ls "$BIN" | head -n 20; exit 1
fi
echo "usando: $CXX"
echo "SDK: $SDK"

# stub so para linkar contra libpreloader.so (o de verdade ja esta no jogo; este NAO vai no pacote).
# Inclui o header real do SDK para exportar exatamente os mesmos simbolos de pl::modmenu.
cat > stub_preloader.cpp <<'EOT'
#include <pl/ModMenu.hpp>
namespace pl::memory {
enum class HookPriority : int {};
int hook(void*, void*, void**, HookPriority) { return 0; }
int unhook(void*, void*) { return 0; }
}
namespace pl::modmenu {
bool registerModule(const ModuleInfo&) { return true; }
void unregisterModule(std::string_view) {}
}
EOT
$CXX -std=c++20 -I"$SDK/include" -shared -fPIC -Wl,-soname,libpreloader.so stub_preloader.cpp -o libpreloader.so

rm -f LeviShader.so   # garante que nao sobra um .so antigo se a compilacao falhar
$CXX -std=c++20 -O2 -fPIC -fvisibility=hidden -I"$SDK/include" -shared floor_reflect.cpp -o LeviShader.so \
  -L. -lpreloader -lGLESv3 -lEGL -llog -static-libstdc++ -Wl,-z,max-page-size=16384
[ -x "$BIN/llvm-strip" ] && "$BIN/llvm-strip" -s LeviShader.so

# a versao do pacote vem do manifest.json (assim o nome do .levipack e o manifest nunca ficam dessincronizados)
VER=$(sed -n 's/.*"version": *"\([^"]*\)".*/\1/p' manifest.json | head -n1)
[ -n "$VER" ] || { echo "nao achei a versao no manifest.json"; exit 1; }
rm -f LeviShader-*.levipack
zip -j "LeviShader-$VER.levipack" manifest.json LeviShader.so
echo "pronto: LeviShader-$VER.levipack  ($(grep -o 'FloorReflect [0-9.]* instalado' floor_reflect.cpp | head -n1))"
