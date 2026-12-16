#!/usr/bin/env python3
"""Мутационное тестирование набора тестов HamArc.

Для каждой мутабельной строки lib/ и bin/ вносит одну правку во временной копии
лабы, пересобирает набор и гоняет тесты. Выживший мутант — это строка, баг в
которой набор не ловит. Сам репозиторий лабы не изменяется: воркеры работают с
копиями lib/ и bin/ во временной папке.

    python3 scripts/mutants.py
    python3 scripts/mutants.py --files lib/hamming.cpp
    python3 scripts/mutants.py --jobs 8 --budget 900 --report survivors.txt
"""

import argparse
import os
import queue
import re
import shutil
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

SOURCES = [
    "lib/hamming.cpp",
    "lib/arg_parser.cpp",
    "lib/storage.cpp",
    "bin/main.cpp",
]

# Шаг проверки: имя -> (программа, фильтр тестов).
STEPS = {
    "L0hamming": ("probe_hamming", "L0Hamming"),
    "L0args": ("probe_args", "L0Args"),
    "L0storage": ("probe_storage", "L0Storage"),
    "L1": ("hamarc_unit", "L1"),
    "L2": ("hamarc_unit", "L2"),
    "L3": ("hamarc_unit", "L3"),
    "L4": ("hamarc_unit", "L4"),
    "L5": ("hamarc_cli", "L5"),
}

TARGETS = ["hamarc_unit", "hamarc_cli", "probe_hamming", "probe_args",
           "probe_storage"]

# Какой шаг видит изменения в файле: с него начинается проверка.
PRIMARY_LAYERS = {
    "lib/hamming.cpp": ["L0hamming", "L1"],
    "lib/arg_parser.cpp": ["L0args", "L3"],
    "lib/storage.cpp": ["L0storage", "L2"],
    "bin/main.cpp": ["L5"],
}

ALL_LAYERS = ["L0hamming", "L0args", "L0storage", "L1", "L2", "L3", "L4", "L5"]

STRING_RE = re.compile(r'"(?:[^"\\]|\\.)*"|\'(?:[^\'\\]|\\.)*\'')
NUMBER_RE = re.compile(r"(?<![A-Za-z0-9_.])(\d+)(?![A-Za-z0-9_.])")


def mask_strings(line):
    """Прячет строковые литералы, чтобы не мутировать тексты сообщений."""
    return STRING_RE.sub(lambda match: "\0" * len(match.group(0)), line)


def replace_once(line, masked, old, new):
    position = masked.find(old)
    if position < 0:
        return None
    return line[:position] + new + line[position + len(old):]


THROW_STRING_RE = re.compile(
    r'^(\s*(?:throw std::runtime_error\(|return ))"(?:[^"\\]|\\.)*"')


def mutate_message(line):
    """Подменяет текст сообщения: это тоже наблюдаемое поведение."""
    match = THROW_STRING_RE.match(line)
    if match is None:
        return None
    return line[: match.end(1)] + '"mutated message"' + line[match.end(0):]


def mutate_number(line, masked):
    for match in NUMBER_RE.finditer(masked):
        value = int(match.group(1))
        replacement = "1" if value == 0 else str(value + 1)
        return line[: match.start(1)] + replacement + line[match.end(1):]
    return None


# Порядок важен: на строку берётся первая подошедшая мутация.
TOKEN_MUTATIONS = [
    (" <= ", " < "),
    (" >= ", " > "),
    (" == ", " != "),
    (" != ", " == "),
    (" && ", " || "),
    (" || ", " && "),
    (" < ", " <= "),
    (" > ", " >= "),
    ("return true;", "return false;"),
    ("return false;", "return true;"),
    (" ^= ", " |= "),
    (" ^ ", " | "),
    (" |= ", " ^= "),
    (" >> ", " << "),
    (" << ", " >> "),
    ("++", "--"),
    ("(!", "("),
]

SKIP_LINE = re.compile(
    r"^\s*(#|//|\}|\{|$|namespace|using|class|struct|enum|public:|private:|protected:)"
)


def mutations_for_file(path, text, step):
    lines = text.split("\n")
    mutants = []
    for number, line in enumerate(lines, start=1):
        if SKIP_LINE.match(line):
            continue
        masked = mask_strings(line)
        changed = None
        for old, new in TOKEN_MUTATIONS:
            changed = replace_once(line, masked, old, new)
            if changed is not None:
                break
        if changed is None:
            changed = mutate_number(line, masked)
        if changed is None:
            changed = mutate_message(line)
        if changed is None or changed == line:
            continue
        mutants.append(
            {
                "file": path,
                "line": number,
                "before": line.strip(),
                "after": changed.strip(),
                "text": "\n".join(lines[: number - 1] + [changed] + lines[number:]),
            }
        )
    if step > 1:
        mutants = mutants[::step]
    return mutants


class Worker:
    def __init__(self, index, root, lab, gtest_src, jobs_per_build):
        self.index = index
        self.lab = os.path.join(root, "w%d" % index, "lab")
        self.build = os.path.join(root, "w%d" % index, "build")
        self.jobs = jobs_per_build
        for name in ("lib", "bin"):
            target = os.path.join(self.lab, name)
            if os.path.exists(target):
                shutil.rmtree(target)
            shutil.copytree(os.path.join(lab, name), target)
        command = [
            "cmake",
            "-S",
            HERE,
            "-B",
            self.build,
            "-DHAMARC_DIR=" + self.lab,
            "-DCMAKE_BUILD_TYPE=Release",
        ]
        if gtest_src:
            command.append("-DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=" + gtest_src)
        subprocess.run(command, check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)
        subprocess.run(
            ["cmake", "--build", self.build, "--target"] + TARGETS +
            ["-j", str(self.jobs)],
            check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        )

    def write_source(self, relative, text):
        with open(os.path.join(self.lab, relative), "w") as handle:
            handle.write(text)

    def build_once(self, timeout):
        result = subprocess.run(
            ["cmake", "--build", self.build, "--target"] + TARGETS +
            ["-j", str(self.jobs)],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=timeout,
        )
        return result.returncode == 0

    def run_layer(self, layer, timeout):
        binary, prefix = STEPS[layer]
        environment = dict(os.environ)
        environment["HAMARC_TEST_BUDGET"] = "fast"
        result = subprocess.run(
            [os.path.join(self.build, binary), "--gtest_filter=%s*" % prefix,
             "--gtest_brief=1", "--gtest_fail_fast"],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=timeout,
            env=environment,
        )
        return result.returncode == 0


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--lab", default=os.path.join(HERE, ".."))
    parser.add_argument("--files", nargs="*", default=SOURCES)
    parser.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) // 2))
    parser.add_argument("--budget", type=float, default=900.0,
                        help="потолок по настенному времени, секунды")
    parser.add_argument("--timeout", type=float, default=30.0,
                        help="таймаут на одного мутанта, секунды")
    parser.add_argument("--step", type=int, default=1,
                        help="брать каждую N-ю мутабельную строку")
    parser.add_argument("--sample", type=int, default=0,
                        help="ограничить число мутантов")
    parser.add_argument("--work", default="")
    parser.add_argument("--report", default="")
    arguments = parser.parse_args()

    work = arguments.work or os.path.join(HERE, "build", "mutants")
    lab = os.path.abspath(arguments.lab)
    originals = {}
    mutants = []
    for relative in arguments.files:
        path = os.path.join(lab, relative)
        if not os.path.exists(path):
            print("нет файла: %s" % path)
            return 2
        with open(path) as handle:
            text = handle.read()
        originals[relative] = text
        mutants.extend(mutations_for_file(relative, text, arguments.step))
    if arguments.sample:
        stride = max(1, len(mutants) // arguments.sample)
        mutants = mutants[::stride][: arguments.sample]

    gtest_src = os.path.join(HERE, "build", "_deps", "googletest-src")
    if not os.path.isdir(gtest_src):
        gtest_src = ""

    print("мутантов: %d, воркеров: %d, потолок: %.0f с"
          % (len(mutants), arguments.jobs, arguments.budget))
    print("готовлю воркеров (сборка gtest в каждом)...")

    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)

    started = time.time()
    build_jobs = max(1, (os.cpu_count() or 4) // arguments.jobs)
    workers = []
    setup_errors = []

    def setup(index):
        try:
            workers.append(Worker(index, work, lab, gtest_src, build_jobs))
        except Exception as error:  # noqa: BLE001
            setup_errors.append(error)

    threads = [threading.Thread(target=setup, args=(index,))
               for index in range(arguments.jobs)]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()
    if setup_errors or not workers:
        print("не удалось подготовить воркеров: %s" % setup_errors[:1])
        return 2
    print("готово за %.0f с, гоню мутантов" % (time.time() - started))

    tasks = queue.Queue()
    for mutant in mutants:
        tasks.put(mutant)

    lock = threading.Lock()
    stats = {"killed": 0, "survived": 0, "timeout": 0, "invalid": 0, "done": 0}
    survivors = []
    timeouts = []
    deadline = started + arguments.budget

    def work_loop(worker):
        while True:
            if time.time() > deadline:
                return
            try:
                mutant = tasks.get_nowait()
            except queue.Empty:
                return
            relative = mutant["file"]
            worker.write_source(relative, mutant["text"])
            verdict = "killed"
            try:
                if not worker.build_once(arguments.timeout * 3):
                    verdict = "invalid"
                else:
                    layers = list(PRIMARY_LAYERS[relative])
                    rest = [name for name in ALL_LAYERS if name not in layers]
                    verdict = "survived"
                    for layer in layers + rest:
                        if not worker.run_layer(layer, arguments.timeout):
                            verdict = "killed"
                            break
            except subprocess.TimeoutExpired:
                verdict = "timeout"
            finally:
                worker.write_source(relative, originals[relative])
            with lock:
                stats[verdict] += 1
                stats["done"] += 1
                if verdict == "survived":
                    survivors.append(mutant)
                if verdict == "timeout":
                    timeouts.append(mutant)
                if stats["done"] % 25 == 0:
                    print("  %d/%d, прошло %.0f с"
                          % (stats["done"], len(mutants), time.time() - started))

    threads = [threading.Thread(target=work_loop, args=(worker,))
               for worker in workers]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()

    elapsed = time.time() - started
    not_run = len(mutants) - stats["done"]
    print()
    print("всего: %d   убито: %d   выжило: %d   таймаут: %d   не компилируется: %d"
          "   не проверено: %d"
          % (len(mutants), stats["killed"], stats["survived"], stats["timeout"],
             stats["invalid"], not_run))
    print("время: %dм %02dс" % (int(elapsed) // 60, int(elapsed) % 60))

    lines = []
    for mutant in sorted(survivors, key=lambda item: (item["file"], item["line"])):
        lines.append("%s:%d\n    было : %s\n    стало: %s"
                     % (mutant["file"], mutant["line"], mutant["before"],
                        mutant["after"]))
    if lines:
        print()
        print("выжившие (эти строки тесты не ловят):")
        for line in lines:
            print("  " + line)
    if timeouts:
        print()
        print("таймаут (считается убитым: зависание — тоже пойманный баг):")
        for mutant in timeouts:
            print("  %s:%d: %s" % (mutant["file"], mutant["line"], mutant["before"]))
    if arguments.report:
        with open(arguments.report, "w") as handle:
            handle.write("\n".join(lines) + "\n")
    return 1 if survivors or not_run else 0


if __name__ == "__main__":
    sys.exit(main())
