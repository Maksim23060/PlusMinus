#include "plusminus/vm.hpp"
#include <mutex>
#include <thread>
#include <utility>
#include <vector>
#include <iostream>
#include <atomic>
#include <sstream>
#include <string>

double VM::run(const std::vector<Command>& program) {
    vars.clear();
    output.clear();
    functions.clear();
    namedLocks.clear();
    threads.clear();

    // Сбрасываем счетчик имен потоков для нового запуска
    nextThreadNum = 1;

    // Очищаем статистику от предыдущих запусков
    {
        std::lock_guard<std::mutex> lock(opsMutex);
        threadOps.clear();
    }

    // PRE-SCAN: регистрируем все функции ДО запуска потоков.
    // Это делает functions read-only во время выполнения -> безопасно без мьютекса.
    for (size_t i = 0; i < program.size(); ++i) {
        if (program[i].op == OpCode::FuncDef || program[i].op == OpCode::ProcDef) {
            FuncInfo fi;
            fi.params = program[i].params;
            fi.bodyStart = program[i].target;
            functions[program[i].name] = fi;
        }
    }

    // Создаем счетчик для главного потока и регистрируем его под именем "Main"
    auto mainCounter = std::make_shared<std::atomic<uint64_t>>(0);
    {
        std::lock_guard<std::mutex> lock(opsMutex);
        threadOps["Main"] = mainCounter;
    }

    double result = 0.0;
    try {
        // Главный поток: startIp=0, нет кадров, не выходим при Return. 
        result = executeThread(program, 0, {}, false, mainCounter);
    }
    catch (...) {
        // Прибираем за собой потоки, чтобы не было std::terminate
        std::vector<std::thread> toJoin;
        {
            std::lock_guard<std::mutex> lock(threadsMutex);
            toJoin = std::move(threads);
        }
        for (auto& t : toJoin) if (t.joinable()) t.join();

        // Выводим статистику даже если программа упала с ошибкой
        reportThreadStats();
        throw;
    }

    // Ждем завершения всех дочерних потоков (go), чтобы собрать их статистику
    syncAllThreads();

    // Выводим статистику после успешного завершения
    reportThreadStats();

    return result;
}

std::vector<std::pair<std::string, uint64_t>> VM::getThreadStats() const {
    std::lock_guard<std::mutex> lock(opsMutex);
    std::vector<std::pair<std::string, uint64_t>> stats;
    for (const auto& [name, count] : threadOps) {
        // Ключ уже является строкой, просто копируем его
        stats.push_back({ name, count->load() });
    }
    return stats;
}

void VM::syncAllThreads() {
    auto self = std::this_thread::get_id();
    while (true) {
        std::vector<std::thread> toJoin;
        {
            std::lock_guard<std::mutex> lock(threadsMutex);
            std::vector<std::thread> remaining;
            for (auto& t : threads) {
                if (t.get_id() == self) {
                    remaining.push_back(std::move(t)); // не join сами себя
                }
                else {
                    toJoin.push_back(std::move(t));
                }
            }
            threads = std::move(remaining);
        }
        if (toJoin.empty()) break;
        for (auto& t : toJoin) if (t.joinable()) t.join();
    }
}

void VM::reportThreadStats() {
    std::lock_guard<std::mutex> lock(opsMutex);
    uint64_t totalOps = 0;

    this->output += "\n=== Thread Statistics ===\n";
    for (const auto& [name, count] : threadOps) {
        uint64_t ops = count->load(std::memory_order_relaxed);
        // Выводим красивое строковое имя
        this->output += "Thread: " + name + " | Operations: " + std::to_string(ops) + "\n";
        totalOps += ops;
    }
    this->output += "------------------------\n";
    this->output += "TOTAL Operations: " + std::to_string(totalOps) + "\n";
    this->output += "========================\n";
}

uint64_t VM::getTotalOperations() const {
    std::lock_guard<std::mutex> lock(opsMutex);
    uint64_t total = 0;
    for (const auto& [name, count] : threadOps) {
        total += count->load();
    }
    return total;
}