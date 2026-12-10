// imu-relay · 版本 2（多线程）：生产者/消费者
//
// v1 是一个人干所有活：读文件 -> 解析 -> 统计
// v2 拆成两个人分工：
//   生产者线程：读文件、解析，往队列里放数据
//   消费者线程：从队列里取数据，做统计
//
// 新增的三个关键角色（JD"多线程"要求的核心）：
//   std::thread             线程 = 同时干活的人
//   std::mutex              锁   = 同一时刻只允许一个人碰队列
//   std::condition_variable 门铃 = 生产者放了数据就摇铃叫醒消费者

#include <fstream>
#include <sstream>
#include <string>
#include <deque>
#include <vector>
#include <iostream>
#include <filesystem>
#include <thread>
#include <mutex>
#include <condition_variable>

struct ImuSample {
    double t_ms;
    double pitch;
    double roll;
    double yaw;
};

// ============ 线程安全队列（v2 的灵魂） ============
// 为什么需要它：两个线程同时读写同一个队列，会互相踩脚（数据竞争），
// 轻则数据错乱，重则程序崩溃。所以要加锁、要门铃。
class SampleQueue {
public:
    // 生产者调用：放入一条数据
    void push(ImuSample s) {
        {
            // lock_guard：构造时上锁，离开作用域自动解锁（RAII，忘了解锁也不会死锁）
            std::lock_guard<std::mutex> lock(mutex_);
            queue_.push_back(std::move(s));   // move：把数据"搬"进队列，避免拷贝
        }
        cv_.notify_one();   // 摇铃：有新数据了
    }

    // 消费者调用：取一条数据。队列空就睡等，直到有数据或生产者宣布收工
    // 返回 false 表示：收工了且没数据了
    bool pop(ImuSample& out) {
        std::unique_lock<std::mutex> lock(mutex_);
        // wait(锁, 条件)：条件不满足就解锁睡觉；被摇铃醒来后重新检查条件
        cv_.wait(lock, [this] { return !queue_.empty() || finished_; });
        if (queue_.empty()) return false;   // 收工信号且队列空 -> 返回 false
        out = std::move(queue_.front());
        queue_.pop_front();
        return true;
    }

    // 生产者调用：数据全部发完，宣布收工
    void finish() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            finished_ = true;
        }
        cv_.notify_all();   // 叫醒所有睡着的人：该收工了
    }

private:
    std::deque<ImuSample> queue_;   // 底层容器：双端队列
    std::mutex mutex_;
    std::condition_variable cv_;
    bool finished_ = false;
};

// 解析一行 CSV（和 v1 相同）
bool parseLine(const std::string& line, ImuSample& out) {
    std::stringstream ss(line);
    std::string field;
    std::vector<double> values;
    while (std::getline(ss, field, ',')) {
        if (field.empty()) return false;
        try {
            values.push_back(std::stod(field));
        } catch (...) {
            return false;
        }
    }
    if (values.size() != 4) return false;
    out.t_ms = values[0];
    out.pitch = values[1];
    out.roll = values[2];
    out.yaw = values[3];
    return true;
}

// ============ 生产者：读文件 + 解析 + 入队 ============
// RAII 守卫：无论 producer 从哪条路径退出，都保证摇铃收工
struct FinishGuard {
    SampleQueue& q;
    ~FinishGuard() { q.finish(); }
};

void producer(const std::string& path, SampleQueue& q, int& bad) {
    FinishGuard guard{q};
    std::ifstream file(path);
    if (!file.is_open()) return;
    std::string line;
    std::getline(file, line);            // 跳过表头
    while (std::getline(file, line)) {
        if (line.empty()) continue;
        ImuSample s;
        if (parseLine(line, s)) {
            q.push(s);
        } else {
            ++bad;
        }
    }
    // 原 q.finish() 已删除：FinishGuard 析构时会自动调用
}

// ============ 消费者：出队 + 统计 ============
void consumer(SampleQueue& q, int& count, double& pitchSum, double& rollSum,
              ImuSample& first, ImuSample& last) {
    ImuSample s;
    while (q.pop(s)) {                   // 队列有数据就一直取
        if (count == 0) first = s;       // 第一条
        last = s;                        // 不断覆盖，循环结束就是最后一条
        ++count;
        pitchSum += s.pitch;
        rollSum += s.roll;
    }
}

int main(int argc, char* argv[]) {
    std::string path = (argc > 1) ? argv[1] : "data/imu.csv";
    if (!std::filesystem::exists(path)) {
        std::cerr << "ERROR: file not found: " << path << "\n";
        return 1;
    }

    SampleQueue q;
    int count = 0, bad = 0;
    double pitchSum = 0.0, rollSum = 0.0;
    ImuSample first{}, last{};

    // 开两个线程，各自跑一个函数。std::ref 表示"传引用"（默认线程参数是拷贝）
    std::thread prodThread(producer, path, std::ref(q), std::ref(bad));
    std::thread consThread(consumer, std::ref(q), std::ref(count),
                           std::ref(pitchSum), std::ref(rollSum),
                           std::ref(first), std::ref(last));

    prodThread.join();   // join = 等这个线程干完活再继续往下走
    consThread.join();

    if (count == 0) {
        std::cerr << "ERROR: no valid samples in " << path << "\n";
        return 1;
    }

    std::cout << "==== IMU relay v2 (two threads) ====\n";
    std::cout << "file      : " << std::filesystem::absolute(path) << "\n";
    std::cout << "samples   : " << count << " (bad lines: " << bad << ")\n";
    std::cout << "duration  : " << (last.t_ms - first.t_ms) << " ms\n";
    std::cout << "pitch avg : " << pitchSum / count << " deg\n";
    std::cout << "roll avg  : " << rollSum / count << " deg\n";
    std::cout << "first     : t=" << first.t_ms << " pitch=" << first.pitch
              << " roll=" << first.roll << " yaw=" << first.yaw << "\n";
    std::cout << "last      : t=" << last.t_ms << " pitch=" << last.pitch
              << " roll=" << last.roll << " yaw=" << last.yaw << "\n";
    return 0;
}