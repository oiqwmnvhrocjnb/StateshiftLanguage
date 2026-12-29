# Stateshift

Компилятор языка программирования со встроенными конечными автоматами.

## Что используется

- Flex — лексический анализ.
- GNU Bison — синтаксический анализ.
- Make — сборка проекта.
- Clang — компиляция кода по стандарту C17.
- Стандартная библиотека C — работа с памятью, строками и вводом-выводом.

## Сборка и запуск в Ubuntu

### 1. Установка зависимостей

```bash
sudo apt install git build-essential flex bison clang
```

### 2. Клонирование репозитория

```bash
git clone https://github.com/oiqwmnvhrocjnb/StateshiftLanguage.git
cd StateshiftLanguage
```

### 3. Сборка компилятора

```bash
make
```

В корне проекта появится файл `translator`.

### 4. Компиляция и запуск [примера](examples/demo.src)

```bash
make demo
./demo
```

## Пример программы и вывод

### Код на Stateshift

```text
// Функции и рекурсия

func square(x: int): int {
    return x * x;
}

func factorial(n) {
    if (n <= 1) {
        return 1;
    }
    return n * factorial(n - 1);
}

// Переменные, константы и ввод

const limit = 10;
var a: int = 7;
var b: float = 2.5;
var flag: bool = true;
var name: string = "";

print "Введите имя:";
input name;
print "Hello, ", name, "!";

// Арифметика и преобразование типов

print "Сложение: ", a + b;
print "Вычитание: ", a - b;
print "Умножение: ", a * b;
print "Деление: ", a / b;
print "Целочисленное деление: ", a / 2;
print "Остаток: ", a % 2;
print int(b), " ", float(a), " ", bool(a), " ", int(flag);

a += 3;
a -= 1;
a *= 2;
a /= 3;
a %= 5;
a++;
a--;
print "Значение a: ", a;

// Логические операции и условия

print a is 1, " ", a != 0, " ", a >= 0, " ", a <= limit;
print flag and (a > 0);
print flag or false;
print not flag;

if (a > limit) {
    print "Число больше предела";
} else if (a > 0) {
    print "Положительное число";
} else {
    print "Ноль или отрицательное число";
}

// Циклы

for (var i = 0; i < 10; i++) {
    if (i is 2) { continue; }
    if (i is 5) { break; }
    print i;
}

var count = 0;
while (count < 3) {
    print count;
    count++;
}

do {
    count--;
    print count;
} while (count > 0);

// Массивы

var numbers[5]: int;
for (var i = 0; i < len(numbers); i++) {
    numbers[i] = square(i);
}
numbers[0] = 100;
print "Массив: ", numbers;

foreach (var value : numbers) {
    print value;
}

// Динамические списки

var values: list<int> = [10, 20, 30];
append(values, 40);
insert(values, 1, 15);
print "Список: ", values;
print "Удалённый элемент: ", remove(values, 0);
print "Последний элемент: ", pop(values);
values[0] += 5;
print "Длина: ", len(values);
print "Срез: ", slice(values, 0, 2);
print "Разворот: ", reverse(values);

// Строки

var text = "Hello" + " World";
text += "!";
print "Строка: ", text;
print "Первый символ: ", text[0];
print "Длина строки: ", len(text);
print "Срез строки: ", slice(text, 0, 5);
print "Сравнение строк: ", text is "Hello World!";

foreach (var ch : text) {
    print ch;
}

// Математические функции

print "Модуль: ", abs(-15);
print "Корень: ", sqrt(81);
print "Минимум: ", min(3, 7);
print "Максимум: ", max(3, 7);
print "Квадрат: ", square(5);
print "Факториал: ", factorial(5);

// Области видимости

{
    var a = 999;
    print "Локальная переменная: ", a;
}
print "Внешняя переменная: ", a;

// Взаимодействующие конечные автоматы

machine door {
    start closed;
    state closed {
        on open -> opened emit turn_on to lamp;
    }
    state opened {
        on close -> closed emit turn_off to lamp;
    }
}

machine lamp {
    start dark;
    state dark { on turn_on -> bright; }
    state bright { on turn_off -> dark; }
}

print "Проверка автоматов: ", verify(door), " ", verify(lamp);
graph door;
print "Доступные события: ", allowed(door);
print "Можно открыть дверь: ", can(door, "open");

emit open to door;
print "Дверь: ", state(door), ", лампа: ", state(lamp);

var event = "close";
emit (event) to door;
print "Дверь: ", state(door), ", лампа: ", state(lamp);

setstate door opened;
print "Принудительное состояние: ", state(door);
reset door;
reset lamp;
print "После сброса: ", state(door), " ", state(lamp);
```

### Вывод при вводе имени «Дмитрий»

```text
Введите имя:
Hello, Дмитрий!
Сложение: 9.5
Вычитание: 4.5
Умножение: 17.5
Деление: 2.8
Целочисленное деление: 3
Остаток: 1
2 7 true 1
Значение a: 1
true true true true
true
true
false
Положительное число
0
1
3
4
0
1
2
2
1
0
Массив: [100, 1, 4, 9, 16]
100
1
4
9
16
Список: [10, 15, 20, 30, 40]
Удалённый элемент: 10
Последний элемент: 40
Длина: 3
Срез: [20, 20]
Разворот: [30, 20, 20]
Строка: Hello World!
Первый символ: H
Длина строки: 12
Срез строки: Hello
Сравнение строк: true
H
e
l
l
o
 
W
o
r
l
d
!
Модуль: 15
Корень: 9
Минимум: 3
Максимум: 7
Квадрат: 25
Факториал: 120
Локальная переменная: 999
Внешняя переменная: 1
Проверка автоматов: true true
Machine door (start: closed)
  State closed
  State opened
  closed | open -> opened | emit turn_on to lamp
  opened | close -> closed | emit turn_off to lamp
Доступные события: [open]
Можно открыть дверь: true
Дверь: opened, лампа: bright
Дверь: closed, лампа: dark
Принудительное состояние: opened
После сброса: closed dark
```
