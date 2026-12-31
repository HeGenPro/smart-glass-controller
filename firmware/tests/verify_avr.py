"""Windows 本机 Arduino AVR Boards 1.8.6 + IRremote 的编译检查，无上传、无串口操作。
会编译 .ino、链接 Arduino 核心、打印使用量。临时目录退出时自动清理。
"""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

def build():
    base = Path(os.environ["LOCALAPPDATA"]) / 'Arduino15/packages/arduino'
    platform = base / 'hardware/avr/1.8.6'
    core = platform / 'cores/arduino'
    tool_dir = base / 'tools/avr-gcc/7.3.0-atmel3.6.1-arduino7/bin'
    ir = Path.home() / 'Documents/Arduino/libraries/IRremote/src'
    source = Path(__file__).resolve().parent.parent / 'GlassUno'
    for path in (ir/'IRremote.hpp', core/'Arduino.h', tool_dir/'avr-g++.exe'):
        if not path.exists():
            raise SystemExit(f'缺少文件 {path}，请改用 Arduino IDE 验证或调整本脚本中的工具链路径')
    with tempfile.TemporaryDirectory(prefix='GlassUno-') as tmp:
        work = Path(tmp)
        for name in ('GlassCore.h', 'GlassUno.ino'):
            shutil.copyfile(source/name, work/name)
        def run(tool, *args):
            subprocess.run([tool_dir / ('avr-' + tool + '.exe'), *args], cwd=work, check=True)
        mcu = '-mmcu=atmega328p'
        common = ['-c','-Os','-flto',mcu,'-DF_CPU=16000000L','-DARDUINO=10819',
                  '-DARDUINO_AVR_UNO','-DARDUINO_ARCH_AVR','-I'+str(core),
                  '-I'+str(platform/'variants/standard'),'-I'+str(ir)]
        opt = ['-ffunction-sections','-fdata-sections']
        cxx = ['-std=gnu++11','-fno-exceptions','-fno-threadsafe-statics',*opt]
        # 草图已显式包含 Arduino.h，且所有函数均在调用前定义，不需自动生成原型。
        run('g++',*common,*cxx,'-Wall','-Wextra','-x','c++','GlassUno.ino','-o','glass.o')
        objects = []
        for p in sorted(core.iterdir()):
            if p.suffix not in ('.c','.cpp','.S'):
                continue
            obj = p.name+'.o'
            if p.suffix == '.cpp':
                run('g++',*common,*cxx,p,'-o',obj)
            elif p.suffix == '.S':
                run('gcc',*common,'-x','assembler-with-cpp',p,'-o',obj)
            else:
                run('gcc',*common,'-std=gnu11','-fno-fat-lto-objects',*opt,p,'-o',obj)
            objects.append(obj)
        run('gcc-ar','rcs','core.a',*objects)
        run('gcc','-Os','-flto','-fuse-linker-plugin','-Wl,--gc-sections',mcu,
            '-o','glass.elf','glass.o','core.a','-lm')
        run('objcopy','-O','ihex','-R','.eeprom','glass.elf','glass.hex')
        run('size','-C','--mcu=atmega328p','glass.elf')
        print('PASS: Uno AVR build and link, no upload')

if __name__ == '__main__':
    build()
