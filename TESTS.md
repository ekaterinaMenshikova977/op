# Тесты для защиты

Набор тестов для поиска подсунутого бага лежит в [harness](harness).
Рассчитан на ветку `deadline_0` — в `main` только пустая заготовка.

```bash
cd harness
cmake --preset default
cmake --build --preset default -j
ctest --preset default
```

Упавший тест называет сломанную функцию и вход, на котором она соврала.
Подробности, разбор слоёв и таблица «упал такой-то тест → сломана такая-то
функция» — в [harness/README.md](harness/README.md).
