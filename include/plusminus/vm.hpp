#pragma once
#include "plusminus/value.hpp"
#include "plusminus/bytecode.hpp"
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include <atomic> // <--- Добавляем для счетчика

class VM {
public:
    std::unordered_map<std::string, Value> vars;
    std::string output;
    std::vector<std::pair<std::string, uint64_t>> getThreadStats() const;

    struct FuncInfo {
        std::vector<std::string> params;
        size_t bodyStart;
    };
    struct Frame {
        std::unordered_map<std::string, Value> locals;
        size_t returnIp;
    };

    std::unordered_map<std::string, FuncInfo> functions;
    std::vector<std::thread> threads;
    std::unordered_map<std::string, std::unique_ptr<std::mutex>> namedLocks;

    // Мьютексы для защиты общего состояния
    std::mutex varsMutex;
    std::mutex outputMutex;
    std::mutex threadsMutex;
    std::mutex locksMutex;

    // Теперь ключ - строка (имя потока)
    std::unordered_map<std::string, std::shared_ptr<std::atomic<uint64_t>>> threadOps;
    mutable std::mutex opsMutex;
    // Счетчик для автоматической генерации имен, если пользователь не указал свое
    std::atomic<int> nextThreadNum{ 1 };

    double run(const std::vector<Command>& program);
    uint64_t getTotalOperations() const;

private:
    // Меняем сигнатуру: теперь передаем указатель на счетчик конкретного потока
    double executeThread(const std::vector<Command>& program, size_t startIp,
        std::vector<Frame> initialFrames, bool stopOnEmptyReturn,
        std::shared_ptr<std::atomic<uint64_t>> opsCounter); // <--- ДОБАВЛЕНО

    void syncAllThreads();
    void reportThreadStats(); // <--- Метод для вывода
};