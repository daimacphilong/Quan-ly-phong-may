$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
$Dist = Join-Path $Root "dist"
$ObjDir = Join-Path $Root "obj"
$SharedDir = Join-Path $Root "src\Shared"
$ParentRoot = Split-Path -Parent $Root

New-Item -ItemType Directory -Force -Path $Dist | Out-Null
New-Item -ItemType Directory -Force -Path $ObjDir | Out-Null

Write-Host "=== Compiling Win32 Resources (5.ico + manifest + v1.5 metadata) ===" -ForegroundColor Cyan
$RcFile = Join-Path $SharedDir "resource.rc"
$ResObj = Join-Path $ObjDir "resource.res"
& windres.exe -I $SharedDir -I $ParentRoot $RcFile -O coff -o $ResObj
if ($LASTEXITCODE -ne 0) { throw "windres failed with exit code $LASTEXITCODE" }

$CommonFlags = @(
    "-std=c++17",
    "-O2",
    "-mwindows",
    "-municode",
    "-DUNICODE",
    "-D_UNICODE",
    "-static",
    "-static-libgcc",
    "-static-libstdc++"
)

$Libs = @(
    "-lws2_32",
    "-liphlpapi",
    "-lgdiplus",
    "-ldwmapi",
    "-lbcrypt",
    "-lcomdlg32",
    "-lcomctl32",
    "-lshell32",
    "-lole32",
    "-luuid",
    "-lpsapi",
    "-ladvapi32",
    "-luxtheme"
)

Write-Host "=== Building QuanLyPhongMay_HocSinh.exe (Native Win32 C++) ===" -ForegroundColor Cyan
$StudentSrc = Join-Path $Root "src\StudentApp\StudentMain.cpp"
$StudentExe = Join-Path $Dist "QuanLyPhongMay_HocSinh.exe"
& g++.exe @CommonFlags $StudentSrc $ResObj -o $StudentExe @Libs
if ($LASTEXITCODE -ne 0) { throw "Student build failed with exit code $LASTEXITCODE" }

Write-Host "=== Building QuanLyPhongMay_GiaoVien.exe (Native Win32 C++) ===" -ForegroundColor Cyan
$TeacherSrc = Join-Path $Root "src\TeacherApp\TeacherMain.cpp"
$TeacherExe = Join-Path $Dist "QuanLyPhongMay_GiaoVien.exe"
& g++.exe @CommonFlags $TeacherSrc $ResObj -o $TeacherExe @Libs
if ($LASTEXITCODE -ne 0) { throw "Teacher build failed with exit code $LASTEXITCODE" }

Write-Host "=== Signing Executables (Bui Minh Hai) ===" -ForegroundColor Cyan
$myCert = Get-ChildItem Cert:\CurrentUser\My -CodeSigningCert | Where-Object { $_.Subject -eq "CN=Bui Minh Hai" } | Select-Object -First 1
if (-not $myCert) {
    $myCert = New-SelfSignedCertificate -Type CodeSigningCert -Subject "CN=Bui Minh Hai" -FriendlyName "Bui Minh Hai - Quan ly phong may" -CertStoreLocation Cert:\CurrentUser\My -NotAfter (Get-Date).AddYears(5)
}
$sigT = Set-AuthenticodeSignature -FilePath $TeacherExe -Certificate $myCert -HashAlgorithm SHA256
$sigS = Set-AuthenticodeSignature -FilePath $StudentExe -Certificate $myCert -HashAlgorithm SHA256
Write-Host ("Ky so GiaoVien: " + $sigT.Status + " | HocSinh: " + $sigS.Status)

Write-Host "=== Build Succeeded! ===" -ForegroundColor Green
Get-ChildItem $Dist -Filter "*.exe" | Format-Table Name, Length, LastWriteTime
