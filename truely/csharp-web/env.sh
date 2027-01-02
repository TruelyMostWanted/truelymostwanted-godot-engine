export T=$(cygpath -m "$PWD")
export DOTNET_ROOT=$T/dotnet12 NUGET_PACKAGES=$T/nuget-packages DOTNET_MULTILEVEL_LOOKUP=0
K=$T/dotnet12/packs/Microsoft.NET.Runtime.Emscripten.6.0.2; N=12.0.0-alpha.1.26623.1
export EMSDK_TOOLS=$K.Sdk.win-x64/$N/tools
export DOTNET_EMSCRIPTEN_LLVM_ROOT=$EMSDK_TOOLS/bin DOTNET_EMSCRIPTEN_BINARYEN_ROOT=$EMSDK_TOOLS
export DOTNET_EMSCRIPTEN_NODE_JS=$K.Node.win-x64/$N/tools/bin/node.exe EMSDK_PYTHON=$K.Python.win-x64/$N/tools/python.exe
export EM_CONFIG=$EMSDK_TOOLS/emscripten/.emscripten EM_CACHE=$T/emcache FROZEN_CACHE=
export PATH=$(cygpath -u $T/dotnet12):$(cygpath -u $EMSDK_TOOLS/emscripten):$(cygpath -u $EMSDK_TOOLS/bin):$PATH
