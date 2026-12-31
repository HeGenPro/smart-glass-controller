"""Run the actual GlassUno loop() with mock input and verify its serial JSON."""
from pathlib import Path
import json
import tempfile
import subprocess

def main():
    here = Path(__file__).resolve().parent
    with tempfile.TemporaryDirectory(prefix="glass-tests-") as tmp:
        program = Path(tmp)/"check.exe"
        subprocess.run(["g++","-std=c++11","-Wall","-Wextra","-pedantic",
                        "-Imock","check.cpp","-o",str(program)], cwd=here, check=True)
        result = subprocess.run([str(program)], cwd=here, check=True, capture_output=True)
    rows = [json.loads(row) for row in result.stdout.splitlines()]
    assert all(set(r)==set("mode target output enabled reason humidity temp light rain uv seq ack pending uptime_ms".split()) for r in rows)
    assert all(r["enabled"] is False and r["pending"]==(r["target"]!=r["output"]) for r in rows)
    assert [r["ack"] for r in rows if r["ack"]] == ["STATUS","CLEAR","ERROR","FOG","AUTO","STATUS"]
    assert [r["seq"] for r in rows if r["ack"]] == [0,1,1,2,3,3]
    assert rows[0]["reason"] == "STARTUP" and rows[0]["humidity"] is None
    assert any(r["humidity"]==45.2 and r["temp"] is not None for r in rows)
    assert any(r["reason"]=="SENSOR" and r["temp"] is None for r in rows)
    assert rows[-1]["output"]=="FOG"
    # 两种网桥共用同一份模拟串口记录。接口变化时提醒同步更新测试数据。
    fixture = here.parents[1] / "esp32/uno_sample.jsonl"
    expected = [json.loads(line) for line in fixture.read_text("utf8").splitlines()]
    assert rows == expected, "Serial trace differs from the shared bridge fixture"
    print(f"PASS: policy, parser, DHT11 pulses, IR, timing, D6 protection and {len(rows)} JSON frames")
    print("Example command reply:", next(r for r in rows if r["ack"]=="FOG"))

if __name__ == "__main__":
    main()
