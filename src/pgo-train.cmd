@echo off
setlocal
set "engine=%~dp0..\bin\%~1"
set "weights=%~f2"
set "work=%~dp0..\bin\train-%RANDOM%-%RANDOM%"
mkdir "%work%" || exit /b 1
pushd "%work%" || exit /b 1
set "rc=1"
"%engine%" -eval-file "%weights%" -n 1 -l 60 -solve "%~dp0..\problem\fforum-20-39.obf" >nul || goto done
"%engine%" -eval-file "%weights%" -n 1 -l 18 -auto-store on -auto-start on -repeat %3 -auto-quit on -mode 2 -book-file book.pgo <nul >nul || goto done
if "%3"=="4" (
    "%engine%" -eval-file "%weights%" -n 4 -l 1 -h 14 -verbose 0 -book-file book.pgo <"%~dp0pgo-book.txt" >nul || goto done
)
set "rc=0"
:done
del /q book*.pgo* 2>nul
popd
rmdir "%work%" || exit /b 1
exit /b %rc%
