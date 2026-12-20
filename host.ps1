param([string]$Prefix="$HOME/miniconda3/Library")
$ErrorActionPreference="Stop"
New-Item -ItemType Directory -Force out | Out-Null
$env:PATH="$Prefix/bin;$env:PATH"
foreach($name in "hello","bench","net","reader"){
    if(!(Test-Path "$name.c")){continue}
    $opts=@()
    if($name -in "net","reader"){$opts=@("-I$Prefix/include","$Prefix/bin/libcurl.dll")}
    gcc -Os -Wall -Wextra -Werror "$name.c" @opts -o "out/$name.exe"
    if($LASTEXITCODE){throw "gcc $name"}
}
