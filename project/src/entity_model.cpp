// Модель сущностей. Занятия 3.2 и 3.3. См. entity_model.h.
//
// ЭТОТ ФАЙЛ ВЫДАН ГОТОВЫМ. Скопируйте его в `src/` поверх файла занятия 3.2 —
// и дальше он ваш: на 4.1 вы переписываете хранилище по замеру.
//
// От файла занятия 3.2 отличается двумя местами, оба помечены «ЗАНЯТИЕ 3.3»:
// `NoteFileWrite` запоминает, что путь появился переименованием,
// а `GetFilesCreatedBy` умеет такие пути пропускать.
//
// Почему выдан. Два вектора, линейный поиск и обходы в лоб — ни одной
// хитрости, и учить тут нечему: занятие 3.3 про move-семантику, а не про
// перебор векторов. Ценно здесь другое — у агента есть память о связях,
// а не только о последних событиях, — и видно это по тому, как модель
// используется, а не по тому, как она написана.
//
// Прочитать всё равно стоит, и в первую очередь `Observe`: планировщик
// реагирования не читает ничего, кроме этой модели, а на 4.1 вы её
// переписываете.

#include "entity_model.h"

#include <cstddef>
#include <format>
#include <string>
#include <vector>

#include "fields.h"

namespace nano_edr {
namespace {

// Значение поля или пустая строка. Отсутствие поля здесь не отказ: журнал
// пишет чужой код, и `process_start` без cmdline — нормальное событие.
std::string FieldOrEmpty(const Event& event, const std::string& key) {
    const std::string* value = FindField(event, key);
    return value != nullptr ? *value : std::string();
}

// Предел глубины обхода. Нужен не от кривых данных, а от переиспользования
// pid: `1042 -> 880 -> 1042` — цикл, которого в реальной системе быть
// не может, а в модели с ключом-pid может. Явная проверка на повтор ниже
// ловит его точнее, предел — последняя страховка.
constexpr std::size_t kMaxDepth = 64;

// Насколько давно мог быть записан файл, из которого запустился процесс.
//
// Окно про смысл, а не про скорость: дроппер запускает сброшенный файл
// сразу — секунды, не часы. Файл, записанный вчера и упомянутый в командной
// строке сегодня, это не сброс, а обычная работа с документом.
//
// Ускорения от него ждать не стоит, и это проверено: на нагрузочном сценарии
// окно не отсекает почти ничего, потому что путей в модели немного и все они
// перезаписываются постоянно. Дорого в модели совсем другое — линейный поиск
// в Observe, см. заметку у MutableProcess.
constexpr uint64_t kSpawnSourceWindowMs = 60000;

// Две мелочи ниже в проекте уже есть — в вашем `text.h`. Здесь они
// повторены намеренно: этот файл выдан готовым и обязан собираться у любого,
// а как называются функции в `text.h`, курс не фиксирует — его пишете вы.
// Десять строк ради независимости выдачи. После копирования можете заменить
// их своими, файл ваш.

char LowerAscii(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

// Упомянут ли путь в командной строке. Без учёта регистра: в командной строке
// путь пишут как придётся, а файловая система Windows регистр не различает.
bool PathMentioned(const std::string& cmdline, const std::string& path) {
    if (path.empty() || path.size() > cmdline.size()) {
        return false;
    }
    for (std::size_t at = 0; at + path.size() <= cmdline.size(); ++at) {
        std::size_t i = 0;
        while (i < path.size() &&
               LowerAscii(cmdline[at + i]) == LowerAscii(path[i])) {
            ++i;
        }
        if (i == path.size()) {
            return true;
        }
    }
    return false;
}

// Имя файла из пути: всё после последнего разделителя. Разделителями
// считаются оба, и обратный, и прямой: журнал пишет чужой код, и полагаться
// на один из них не стоит.
std::string FileName(const std::string& path) {
    const std::size_t at = path.find_last_of("\\/");
    return at == std::string::npos ? path : path.substr(at + 1);
}

bool Contains(const std::vector<std::string>& list, const std::string& value) {
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i] == value) {
            return true;
        }
    }
    return false;
}

}  // namespace

// --- запись и вытеснение ---------------------------------------------------

ProcessRecord* EntityModel::MutableProcess(const std::string& pid) {
    ProcessRecord& record = processes_[pid];
    record.pid = pid;
    return &record;
}

FileRecord* EntityModel::MutableFile(const std::string& path) {
    FileRecord& record = files_[path];
    record.path = path;
    return &record;
}

void EntityModel::NoteFileWrite(const Event& event, const std::string& path,
                                bool created, bool from_move) {
    if (path.empty()) {
        return;
    }
    FileRecord* file = MutableFile(path);
    file->writer_pid = event.pid();
    file->last_write = event.ts();
    file->deleted = false;
    if (created || file->creator_pid.empty()) {
        // Создатель запоминается один раз. Если файл существовал до подписки
        // и первым событием была запись — создателем считается тот, кто
        // записал первым, и это ровно то, что модель может знать.
        file->creator_pid = event.pid();
        // ЗАНЯТИЕ 3.3. Вместе с создателем запоминается и способ: запись или
        // переименование. Записывается только при первом появлении пути —
        // иначе шифровальщик, дописавший в свой .locked ещё раз, «перестал бы»
        // получать его переименованием.
        file->from_move = from_move;
    }
}

void EntityModel::Observe(const Event& event) {
    // Любое событие с pid делает процесс известным — хотя бы по номеру.
    // Именно поэтому цепочка предков в фишинговом сценарии доходит до 880:
    // сам winword.exe не запускался при агенте, но записал файл.
    if (!event.pid().empty()) {
        MutableProcess(event.pid());
    }

    switch (event.event_type()) {
        case EventType::kProcessStart: {
            if (event.pid().empty()) {
                return;
            }
            ProcessRecord* process = MutableProcess(event.pid());
            // Перезапись, а не новая запись: ключ — pid, и старый процесс
            // с тем же номером из модели исчезает. Ограничение сознательное,
            // см. заголовок.
            process->ppid = FieldOrEmpty(event, "ppid");
            process->image = FieldOrEmpty(event, "image");
            process->cmdline = FieldOrEmpty(event, "cmdline");
            process->start = event.ts();
            process->alive = true;
            break;
        }
        case EventType::kProcessEnd: {
            if (!event.pid().empty()) {
                MutableProcess(event.pid())->alive = false;
            }
            break;
        }
        case EventType::kFileCreate:
            NoteFileWrite(event, FieldOrEmpty(event, "path"), true);
            break;
        case EventType::kFileWrite:
            NoteFileWrite(event, FieldOrEmpty(event, "path"), false);
            break;
        case EventType::kFileDelete: {
            const std::string path = FieldOrEmpty(event, "path");
            if (!path.empty()) {
                MutableFile(path)->deleted = true;
            }
            break;
        }
        case EventType::kFileMove: {
            // Переименование — два действия над двумя путями. Источник
            // исчезает, цель появляется, и появляется от того, кто
            // переименовал. Шифровальщик виден именно так, и именно поэтому
            // цель считается созданной, а не просто записанной.
            const std::string from = FieldOrEmpty(event, "from");
            if (!from.empty()) {
                MutableFile(from)->deleted = true;
            }
            NoteFileWrite(event, FieldOrEmpty(event, "to"), true, true);
            break;
        }
        case EventType::kNetConnect:
        case EventType::kOther:
            break;
    }
}

// --- точечный доступ -------------------------------------------------------

const ProcessRecord* EntityModel::FindProcess(const std::string& pid) const {
    const auto found = processes_.find(pid);
    return found == processes_.end() ? nullptr : &found->second;
}

const FileRecord* EntityModel::FindFile(const std::string& path) const {
    const auto found = files_.find(path);
    return found == files_.end() ? nullptr : &found->second;
}

// --- запросы по связям -----------------------------------------------------

std::vector<std::string> EntityModel::GetAncestorChain(
    const std::string& pid) const {
    std::vector<std::string> chain;

    std::string current = pid;
    while (!current.empty() && chain.size() < kMaxDepth) {
        const ProcessRecord* process = FindProcess(current);
        if (process == nullptr) {
            break;  // знание потока кончилось — цепочка обрывается здесь
        }
        if (Contains(chain, current)) {
            break;  // цикл: pid переиспользован, дальше идти некуда
        }
        chain.push_back(current);
        current = process->ppid;
    }

    return chain;
}

std::vector<std::string> EntityModel::GetProcessTree(
    const std::string& pid) const {
    std::vector<std::string> tree;
    if (FindProcess(pid) == nullptr) {
        return tree;
    }
    tree.push_back(pid);

    for (std::size_t i = 0; i < tree.size() && tree.size() < kMaxDepth; ++i) {
        std::vector<const ProcessRecord*> children;
        for (const auto& [key, record] : processes_) {
            if (record.ppid == tree[i] && !Contains(tree, record.pid)) {
                children.push_back(&record);
            }
        }
        const auto by_start_then_pid = [](const ProcessRecord* a, const ProcessRecord* b) {
            if (a->start.ms != b->start.ms) {
                return a->start.ms < b->start.ms;
            }
            return a->pid < b->pid;
        };
        std::ranges::sort(children, by_start_then_pid);
        for (const ProcessRecord* child : children) {
            if (tree.size() >= kMaxDepth) {
                break;
            }
            tree.push_back(child->pid);
        }
    }

    return tree;
}

std::vector<std::string> EntityModel::GetFilesCreatedBy(
    const std::string& pid, bool brought_only) const {
    std::vector<std::string> paths;
    if (pid.empty()) {
        return paths;
    }
    for (const auto& [path, file] : files_) {
        if (file.creator_pid != pid) {
            continue;
        }
        if (brought_only && file.from_move) {
            continue;
        }
        paths.push_back(path);
    }

    std::ranges::sort(paths);
    return paths;
}

const FileRecord* EntityModel::FindSpawnSource(const std::string& pid) const {
    const ProcessRecord* process = FindProcess(pid);
    if (process == nullptr || process->cmdline.empty()) {
        return nullptr;
    }
    const FileRecord* bt = nullptr;
    for (const auto& [path, file] : files_) {
        if (path.empty() || path.size() > process->cmdline.size()) {
            continue;
        }
        if (process->start.ms < file.last_write.ms ||
            process->start.ms - file.last_write.ms > kSpawnSourceWindowMs) {
            continue;
        }
        if (!PathMentioned(process->cmdline, path)) {
            continue;
        }
        if (bt == nullptr || bt->last_write.ms < file.last_write.ms ||
            (bt->last_write.ms == file.last_write.ms && path < bt->path)) {
            bt = &file;
        }
    }
    return bt;
}

std::string EntityModel::DescribeChain(const std::string& pid) const {
    const std::vector<std::string> chain = GetAncestorChain(pid);
    if (chain.empty()) {
        return std::string();
    }

    // Цепочка приходит от процесса к корню, а читается наоборот: сначала кто
    // всё начал. Обход с конца — весь разворот.
    std::string text;
    for (std::size_t i = chain.size(); i > 0; --i) {
        if (!text.empty()) {
            text += '>';
        }
        const std::string& current = chain[i - 1];
        const ProcessRecord* process = FindProcess(current);
        text += current;
        if (process != nullptr && !process->image.empty()) {
            // Только имя файла: полный путь к образу в одну строку детекта
            // не влезает и не читается.
            text += std::format("({})", FileName(process->image));
        }
    }
    return text;
}

}  // namespace nano_edr