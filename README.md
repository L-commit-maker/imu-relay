# imu-relay

Multi-threaded IMU sensor data relay — a C++17 learning/portfolio project.
Pipeline: CSV replay (simulated IMU) -> parse -> thread queue -> filter -> UDP forward.

## Roadmap
- [x] v1: single-thread CSV parse + stats
- [ ] v2: producer/consumer threads + mutex + condition_variable
- [ ] v3: UDP forwarding via socket
- [ ] v4: CMake packaging, shell script, README docs

## Build
```bash
bash build.sh
```
