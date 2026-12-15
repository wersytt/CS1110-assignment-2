# Assignment III · Звіт про розслідування

## Середовище

- Компілятор і версія: clang++ 23.1.5
- Налагоджувач: gdb 18.1 (GEF)
- Команди збірки й перевірки: clang++ -std=c++17 -g -O0 -Wall -Wextra -pedantic main.cpp job.cpp planner.cpp report.cpp diagnostics.cpp -o print_queue && ./print_queue busy --debug
                              clang++ -std=c++17 -g -O0 -Wall -Wextra -pedantic tests.cpp job.cpp planner.cpp report.cpp diagnostics.cpp -o tests && ./tests
                              clang++ -std=c++17 -g -O1 -fsanitize=undefined -fno-sanitize-recover=undefined main.cpp job.cpp planner.cpp report.cpp diagnostics.cpp -o print_queue_ubsan && ./print_queue_ubsan bulk
## Дефекти

| № | Сценарій або назва тесту | Очікувано | Фактично до | Першопричина і виправлення | Результат після |
| --- | --- | --- | --- | --- | --- |
| 1 | int overflow report test | total_cost_micros == 2'500'000'000 | total_cost_micros == -1'794'967'296 | integer overflow - 2'500 * 1'000'000 = 2'500'000'000. Множення відбувалося у звичайному int (на цій платформі - signed int32_t), у якого максимальне значення - 2147483647. Результат множення перевищував максимум, тож поведінка програми була невизначена. Для виправлення досить додати (std::int64_t) перед одним з множників (або обернути один з множників у static_cast<std::int64_t>()) | total_cost_micros == 2'500'000'000 |
| 2 | test max everything: exact budget should fit | plan.scheduled.size() == 1 | plan.scheduled.size() == 0, проте plan.invalid.size() == 1 | У файлі job.cpp кількість копій порівнювалася з 50 строго (не включаючи 50), а за README мала б порівнюватися нестрого (включно з 50). job.cpp:5: job.copies < 50 -> job.copies <= 50 | plan.scheduled.size() == 1 |
| 3 | priority resolution test | plan.scheduled[0].id == 23, plan.deferred[0] == 22 | plan.scheduled[0].id == 22, plan.deferred[0] == 23 | planner.cpp:25: prioritize(valid) неправильно сортувала валідні запити. Виправлення - повернути знак: (left.priority < right.priority) -> (left.priority > right.priority) | plan.scheduled[0].id == 23, plan.deferred[0] == 22 |
| 4 | | | | | |

## Спостереження в налагоджувачі

### Дефект 2
- Вхідні дані й місце, де став помітним симптом: 100 сторінок, 50 копій, двосторонній друк, 1'000'000 мікрогривень за лист. tests.cpp:55 - перший тест з серії, який провалився, хоча мав пройти.
- Точка зупинки та перехід між модулями: tests.cpp:55
- Перше неправильне значення або рішення, очікуване і фактичне: p plan.scheduled та p plan.deferred показує, що обидва вектори пусті. p plan.invalid знаходить у векторі 1 елемент - а саме, id цього запиту. Чомусь програма вирішила, що цей запит неправильний, хоча він відповідає усім умовам, що є у README. p jobs показує вектор з нашим запитом, де він знаходиться першим (з індексом 0). p valid_job(jobs[0]) повертає 0 (false), а мало б true. Отже, перша проблема десь у valid_job. Для знаходження помилки, повернемось до генерації плану. delete 1 для видалення минулого брейкпоінту, b tests.cpp:54 - переставимо його на 1 строчку раніше, до генерації. За допомогою n та s заходимо у collect_valid, звідти - у valid_job. p valid_pages && valid_copies == 0x0 (false). p valid_pages == 0x1 (true, як і має бути), p valid_copies == 0x0 (false! має бути true). valid_copies неправильно фільтрує кількість копій. p job.copies == 50, а у valid_copies кількість копій порівнюється з 50 за допомогою строгого менше. Ось і перша помилка.

### Дефект 3
- Вхідні дані й місце, де став помітним симптом: 2 запити. для обох: 100 сторінок, 50 копій, двосторонній друк. бюджету вистачає лише на один. Той, у якого вищий пріоритет, має йти першим, однак тести кажуть, що програма веде себе інакше.
- Точка зупинки та перехід між модулями: tests.cpp:99. Там заходимо у генерацію плану за допомогою s. Доходимо до prioritize (оскільки проблема в пріоритетності, справедливо почати перевірку з неї). Перевіряємо jobs - p jobs все ще повертає масив у тому вигляді, у якому ми його подавали (спочатку Priority::normal, потім - Priority::urgent). За допомогою n проходимо цю функцію і перевіряємо jobs знову. За правилами README, там би зараз спочатку мав би бути запит з Priority::urgent, а потім - з Priority::normal. Однак, p jobs показує, що змін не відбулося - як першим і був запит з Priority::normal, та він і залишився. Отже, вектор не змінюється, і Priority::normal залишається першим у списку, через що надалі саме цей запит опрацьовується. Усі помилки у тестах - це просто результат цього неправильно відсортованого списку. 
- Перше неправильне значення або рішення, очікуване і фактичне: prioritize(valid) неправильно відсортовує валідні запити, через що запити нормальної необхідності опрацьовуються раніше за запити термінової необхідності. Варіанти вирішення два - змінити int відповідники типів пріоритетності, або замінити "left.priority < right.priority" на "left.priority > right.priority" (повернути знак). Оскільки змінювати інтерфейс не можна, скористуємося другим варіантом. Кінцеве виправлення: (left.priority < right.priority) -> (left.priority > right.priority).

## Цільовий лог

- Один запис і гіпотеза, яку він перевіряє
- Назви тестів для `debug`, `info` і `off`

## Перевірка UBSan

- Команда запуску: clang++ -std=c++17 -g -O1 -fsanitize=undefined -fno-sanitize-recover=undefined main.cpp job.cpp planner.cpp report.cpp diagnostics.cpp -o print_queue_ubsan && ./print_queue_ubsan bulk
- Повідомлення або місце зупинки в налагоджувачі, рядок і значення до виправлення: report.cpp:23:46: runtime error: signed integer overflow: 3200 * 1000000 cannot be represented in type 'int'
- Результат повторного запуску після виправлення: Job 301 | sheets=3200 | cost_micros=3200000000

## Фінальна перевірка

- Команда, результат повного запуску тестів і код завершення
