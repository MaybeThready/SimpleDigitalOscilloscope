import numpy as np
import pandas as pd
import matplotlib.pyplot as plt
from scipy.optimize import curve_fit
from pathlib import Path
from rich import print
from rich.rule import Rule

plt.rcParams["font.sans-serif"] = ["SimHei"]
plt.rcParams["axes.unicode_minus"] = False

XLSX = Path("./校准.xlsx")

K_1V = 1.0
K_100MV = 1.0
K_2MV = 1.0
B_1V = 0.0
B_100MV = 0.0
B_2MV = 0.0

KVS = [K_1V, K_100MV, K_2MV]
BVS = [B_1V, B_100MV, B_2MV]

K_20MS, B_20MS = 1.0, 0.0
K_2US, B_2US = 1.0, 0.0
K_100NS, B_100NS = 1.0, 0.0

KFS = [K_20MS, K_2US, K_100NS]
BFS = [B_20MS, B_2US, B_100NS]


def evaluate(measured_val, cal_y, target_y):
    pre_acc = np.abs((measured_val - target_y) / target_y)
    pre_min_acc = pre_acc.min()
    pre_max_acc = pre_acc.max()
    pre_mean_acc = pre_acc.mean()

    post_acc = np.abs((cal_y - target_y) / target_y)
    post_min_acc = post_acc.min()
    post_max_acc = post_acc.max()
    post_mean_acc = post_acc.mean()

    return {
        "pre_min_acc": pre_min_acc,
        "pre_max_acc": pre_max_acc,
        "pre_mean_acc": pre_mean_acc,
        "post_min_acc": post_min_acc,
        "post_max_acc": post_max_acc,
        "post_mean_acc": post_mean_acc,
    }


def calibrate_voltage(rg):
    df = pd.read_excel(XLSX, sheet_name="电压")
    df = df[df["量程"] == rg]
    measured_val = df["测量值"].to_numpy()
    target_y = df["真值"].to_numpy()
    K_C = KVS[rg]
    B_C = BVS[rg]

    def func(x, k, b):
        return k * x + b

    def inv_func(y, k, b):
        return (y - b) / k

    x = inv_func(measured_val, K_C, B_C)

    # popt, pcov = curve_fit(
    #     func, x, target_y, sigma=target_y, absolute_sigma=False, p0=[K_C, B_C]
    # )
    popt, pcov = curve_fit(
            func, x, target_y, p0=[K_C, B_C]
        )

    k, b = popt
    cal_y = func(x, k, b)

    eval_result = evaluate(measured_val, cal_y, target_y)

    print(Rule("电压校准结果"))

    print(f"校准后系数\n\tk: {k:.6f}\n\tb: {b:.6f}")

    print(Rule())

    print(f"校准前最小精度: {eval_result['pre_min_acc']*100:.2f}%")
    print(f"校准前最大精度: {eval_result['pre_max_acc']*100:.2f}%")
    print(f"校准前平均精度: {eval_result['pre_mean_acc']*100:.2f}%")

    print(Rule())

    print(f"校准后最小精度: {eval_result['post_min_acc']*100:.2f}%")
    print(f"校准后最大精度: {eval_result['post_max_acc']*100:.2f}%")
    print(f"校准后平均精度: {eval_result['post_mean_acc']*100:.2f}%")

    print(Rule())

    fig, ax = plt.subplots(2, 1, squeeze=False)
    x_val = np.linspace(x.min() - 0.1, x.max() + 0.1, 1000)

    ax[0][0].plot(x_val, func(x_val, K_C, B_C), label="校准前曲线", color="orange")
    ax[0][0].plot(x_val, func(x_val, k, b), label="校准后曲线", color="green")
    ax[0][0].scatter(x, target_y, label="真值点", marker="x")
    ax[0][0].set_xlabel("x")
    ax[0][0].set_ylabel("y")
    ax[0][0].set_title("电压校准曲线")
    ax[0][0].legend()

    ax[1][0].scatter(
        x, (measured_val - target_y) / target_y, label="校准前误差", color="orange"
    )
    ax[1][0].scatter(
        x, (cal_y - target_y) / target_y, label="校准后误差", color="green"
    )
    ax[1][0].axhline(0, color="black", linestyle="--")
    ax[1][0].set_xlabel("x")
    ax[1][0].set_ylabel("误差")
    ax[1][0].set_title("电压校准误差")
    ax[1][0].legend()

    plt.show()


if __name__ == "__main__":
    calibrate_voltage(2)
