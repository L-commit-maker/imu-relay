// imu-relay · 版本 1（单线程）：读 CSV -> 解析 -> 统计打印
// 目标：先跑通数据管道的"地基"，线程和队列是后面的版本再拆进来
//
// 编译方式（不用 CMake 的手搓版）:
//   g++ -std=c++17 -Wall -o relay src/main.cpp
// 正式编译用 build.sh（走 CMake）

#include <fstream>   // std::ifstream 读文件
#include <sstream>   // std::stringstream 拆字符串
#include <string>
#include <vector>
#include <iostream>
#include <filesystem> // C++17: 文件是否存在、绝对路径

// 一条 IMU 采样：时间戳 + 三个欧拉角（俯仰/横滚/偏航）
// 后面版本里这个 struct 会通过队列在两个线程之间传递
struct ImuSample {
    double t_ms;
    double pitch;
    double roll;
    double yaw;
};

// 把一行 CSV 拆成 ImuSample
// 用 stringstream + getline 配 ',' 定界符，是 STL 拆行的标准姿势
bool parseLine(const std::string& line, ImuSample& out) {
    std::stringstream ss(line);
    std::string field;
    std::vector<double> values;   // 4 个字段: t, pitch, roll, yaw

    while (std::getline(ss, field, ',')) {
        // 空字段直接判坏行，stod 解析失败会抛异常也拦住
        if (field.empty()) return false;
        try {
            values.push_back(std::stod(field));
        } catch (...) {
            return false;         // 不是数字 -> 坏数据，丢弃
        }
    }
    if (values.size() != 4) return false;

    out.t_ms  = values[0];
    out.pitch = values[1];
    out.roll  = values[2];
    out.yaw   = values[3];
    return true;
}

// 读整个文件 -> 填充 samples（引用传参，避免拷贝大 vector）
int loadCsv(const std::string& path, std::vector<ImuSample>& samples) {
    std::ifstream file(path);
    if (!file.is_open()) {
        std::cerr << "ERROR: cannot open " << path << "\n";
        return -1;
    }

    std::string line;
    std::getline(file, line);      // 第一行是表头，跳过

    int bad = 0;
    while (std::getline(file, line)) {
        if (line.empty()) continue;
        ImuSample s;
        if (parseLine(line, s)) {
            samples.push_back(s);  // vector 自动扩容，不用管大小
        } else {
            ++bad;
        }
    }
    return bad;                    // 返回坏行数，0 为全好
}

int main(int argc, char* argv[]) {
    // 命令行参数：./relay [csv路径]，不传就用默认值
    std::string path = (argc > 1) ? argv[1] : "data/imu.csv";

    if (!std::filesystem::exists(path)) {
        std::cerr << "ERROR: file not found: " << path << "\n";
        return 1;
    }

    std::vector<ImuSample> samples;
    int bad = loadCsv(path, samples);
    if (samples.empty()) {
        std::cerr << "ERROR: no valid samples in " << path << "\n";
        return 1;
    }

    // 统计：首尾采样、时长、pitch 均值
    const ImuSample& first = samples.front();
    const ImuSample& last  = samples.back();
    double pitchSum = 0.0;
    for (const auto& s : samples) pitchSum += s.pitch;

    std::cout << "==== IMU relay v1 (single thread) ====\n";
    std::cout << "file      : " << std::filesystem::absolute(path) << "\n";
    std::cout << "samples   : " << samples.size() << " (bad lines: " << bad << ")\n";
    std::cout << "duration  : " << (last.t_ms - first.t_ms) << " ms\n";
    std::cout << "pitch avg : " << pitchSum / samples.size() << " deg\n";
    std::cout << "first     : t=" << first.t_ms << " pitch=" << first.pitch
              << " roll=" << first.roll << " yaw=" << first.yaw << "\n";
    std::cout << "last      : t=" << last.t_ms << " pitch=" << last.pitch
              << " roll=" << last.roll << " yaw=" << last.yaw << "\n";
    return 0;
}
