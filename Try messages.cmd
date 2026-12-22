@echo off
title Boo messages
cd /d "%~dp0"
node try-messages.mjs
if errorlevel 1 pause
