@echo off
rem Build and run the host unit tests with the MSVC toolchain.
setlocal
cd /d "%~dp0"
if not exist obj mkdir obj
if not exist ..\out mkdir ..\out
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /W4 /WX- /std:c11 /utf-8 /O2 /MD ^
 /I..\..\Services /I..\..\Services\ui /I..\..\App /I..\..\BSP ^
 /I..\..\Drivers\gps /I..\..\Drivers\mpu6050 /I..\..\Drivers\dht11 ^
 /I..\..\Drivers\ec11 /I..\..\Drivers\light /I..\..\Drivers\w25qxx ^
 /I..\unit /I..\fakes ^
 ..\..\Services\util_crc.c ..\..\Services\util_time.c ..\..\Services\ringbuf.c ^
 ..\..\Services\event_queue.c ..\..\Services\scheduler.c ..\..\Services\protocol.c ^
 ..\..\Services\config_store.c ..\..\Services\trip_store.c ..\..\Services\event_store.c ^
 ..\..\Services\ui\gfx.c ..\..\Services\ui\ui.c ..\..\Services\ui\font_data.c ^
 ..\..\App\app_config.c ..\..\App\trip_stats.c ..\..\App\trip_fsm.c ..\..\App\crash_detect.c ^
 ..\..\App\app_controller.c ^
 ..\..\Drivers\gps\nmea.c ..\..\Drivers\mpu6050\mpu6050.c ..\..\Drivers\dht11\dht11.c ^
 ..\..\Drivers\ec11\ec11.c ..\..\Drivers\light\light.c ..\..\Drivers\light\ap3216c.c ^
 ..\..\Tests\fakes\flash_ram.c ..\..\Tests\fakes\fake_platform.c ^
 ..\..\Tests\unit\test_main.c ..\..\Tests\unit\test_services.c ..\..\Tests\unit\test_time.c ^
 ..\..\Tests\unit\test_nmea.c ..\..\Tests\unit\test_protocol.c ..\..\Tests\unit\test_stats.c ^
 ..\..\Tests\unit\test_fsm.c ..\..\Tests\unit\test_storage.c ..\..\Tests\unit\test_ui.c ^
 ..\..\Tests\unit\test_app.c ..\..\Tests\unit\test_sensors.c ^
 /Fo:obj\ /Fe:host_tests.exe
if errorlevel 1 exit /b 1
host_tests.exe
exit /b %errorlevel%
