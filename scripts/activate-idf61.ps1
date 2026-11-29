# Activa ESP-IDF 6.1 usando su entorno Python 3.11.
# Uso:
#   . .\scripts\activate-idf61.ps1
#   idf.py --version

param(
    [string]$IdfPath = "C:\esp\v6.1\esp-idf",
    [string]$IdfToolsPath = "C:\Espressif",
    [string]$PythonEnv = "C:\Espressif\python_env\idf6.1_py3.11_env"
)

$activate = Join-Path $IdfPath "tools\activate.py"
$python = Join-Path $PythonEnv "Scripts\python.exe"

if (-not (Test-Path $activate)) {
    throw "No se encontr├│ ESP-IDF 6.1 en '$IdfPath'."
}
if (-not (Test-Path $python)) {
    throw "No se encontr├│ el entorno Python de IDF en '$PythonEnv'."
}

$env:IDF_PATH = $IdfPath
$env:IDF_TOOLS_PATH = $IdfToolsPath
$env:IDF_PYTHON_ENV_PATH = $PythonEnv
$env:PYTHONUTF8 = "1"

$exports = & $python $activate --export | Select-Object -Last 1
if (-not $exports) {
    throw "No se pudo generar el script de activaci├│n de ESP-IDF."
}

. $exports
