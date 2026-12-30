"""生成 catalogs/panasonic-a6b.json。

数值范围、单位、字节数逐条抄自松下官方手册 SX-DSV03241 R14.0 第 9-1 节（参数一览）。
对象索引按 BCD 规则：PrX.YY -> 0x3000 + X*0x100 + BCD(YY)。
"""
import json
import pathlib


def index(cls: int, no: int) -> str:
    return f"0x{0x3000 + cls * 0x100 + ((no // 10) << 4) + no % 10:04X}"


P = []


def add(cls, no, name, group, unit, lo, hi, scale=1.0, size=2, **kw):
    P.append({"code": f"Pr{cls}.{no:02d}", "name": name, "group": group, "index": index(cls, no), "bits": size * 8,
              "signed": True, "unit": unit, "scale": scale, "min": lo, "max": hi, **kw})


G1, G2, FF, FLT, AT, LIM, DMP = "第一增益", "第二增益", "前馈", "陷波滤波", "自动整定", "限制与保护", "阻尼控制"

add(0, 2, "实时自动增益调整", AT, "", 0, 6, role="auto_tuning",
    note="非 0 时驱动器会自动改写增益参数。手动整定前须设为 0；A6BE 不支持 6。")
add(0, 3, "实时自动调整刚性", AT, "", 0, 31, note="仅在自动增益调整有效时起作用。")
add(0, 4, "惯量比", AT, "%", 0, 20000, role="inertia_ratio",
    note="负载惯量 / 转子惯量。必须先设准，速度环增益的 Hz 值才有物理意义。")
add(0, 13, "第一转矩限制", LIM, "%", 0, 500, role="torque_limit", note="实际上限由电机最大转矩决定。")

for off, g, tag in ((0, G1, "第一"), (5, G2, "第二")):
    r = (lambda s: {"role": s}) if off == 0 else (lambda s: {})
    add(1, 0 + off, f"{tag}位置环增益", g, "1/s", 0, 30000, 0.1, **r("position_gain"))
    add(1, 1 + off, f"{tag}速度环增益", g, "Hz", 1, 32767, 0.1, **r("velocity_gain"))
    add(1, 2 + off, f"{tag}速度环积分时间常数", g, "ms", 1, 10000, 0.1, special=[9999, 10000],
        note="原始值 9999 = 保持积分，10000 = 积分无效。", **r("velocity_integral"))
    add(1, 3 + off, f"{tag}速度检测滤波", g, "", 0, 5)
    add(1, 4 + off, f"{tag}转矩滤波时间常数", g, "ms", 0, 2500, 0.01, **r("torque_filter"))

add(1, 10, "速度前馈增益", FF, "%", 0, 4000, 0.1, role="velocity_ff")
add(1, 11, "速度前馈滤波", FF, "ms", 0, 6400, 0.01, note="两自由度控制模式下无效。")
add(1, 12, "转矩前馈增益", FF, "%", 0, 2000, 0.1, role="torque_ff", note="依赖准确的惯量比。")
add(1, 13, "转矩前馈滤波", FF, "ms", 0, 6400, 0.01)
add(1, 14, "第二增益设定", G2, "", 0, 1)
add(1, 15, "位置控制增益切换模式", G2, "", 0, 10)

add(2, 0, "自适应滤波模式", FLT, "", 0, 6, note="有效时驱动器自动改写第 3、4 陷波参数。")
for i in range(4):
    base = 1 + 3 * i
    role = {"role": "notch_frequency"} if i == 0 else {}
    note = {"note": "自适应滤波有效时自动设定。"} if i >= 2 else {"note": "设为机械共振频率；5000 = 陷波无效。"}
    add(2, base, f"第 {i + 1} 陷波频率", FLT, "Hz", 50, 5000, special=[5000], **role, **note)
    add(2, base + 1, f"第 {i + 1} 陷波宽度", FLT, "", 0, 20)
    add(2, base + 2, f"第 {i + 1} 陷波深度", FLT, "", 0, 99)
add(2, 14, "第一阻尼频率", DMP, "Hz", 0, 3000, 0.1, note="0.5 Hz 以上有效。")
add(2, 15, "第一阻尼滤波", DMP, "Hz", 0, 1500, 0.1)

P.append({"code": "Pr5.04", "name": "超程驱动禁止输入", "group": LIM, "index": "0x3504", "bits": 16, "signed": True,
          "unit": "", "min": 0, "max": 2, "access": "forbidden",
          "note": "安全红线：关系到超程保护，本软件永久禁止写入，请用 PANATERM 修改。"})

out = {
    "id": "panasonic-a6b",
    "title": "松下 MINAS A6B (EtherCAT)",
    "source": "SX-DSV03241 R14.0 第 9-1 节参数一览；对象索引规则经 A6BE 实机验证 (Pr0.15 = 0x3015)",
    "vendorId": "0x0000066F",
    "params": P,
}
path = pathlib.Path(__file__).resolve().parent.parent / "catalogs" / "panasonic-a6b.json"
text = json.dumps({**out, "params": []}, ensure_ascii=False, indent=2)
rows = ",\n".join("    " + json.dumps(p, ensure_ascii=False) for p in P)
path.write_text(text.replace('"params": []', '"params": [\n' + rows + "\n  ]") + "\n", encoding="utf-8")
print(len(P), "params")
