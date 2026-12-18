#include <pqxx/pqxx>
#include <iostream>
#include <string>
#include <vector>
#include <optional>

struct Client {
    int id;
    std::string first_name;
    std::string last_name;
    std::string email;
    std::vector<std::string> phones;
};

class ClientManager {
public:
    explicit ClientManager(const std::string& connection_string)
        : conn_(connection_string) {
    }

    // 1. Создание структуры БД
    void create_tables() {
        pqxx::work w(conn_);
        w.exec("DROP TABLE IF EXISTS phone CASCADE");
        w.exec("DROP TABLE IF EXISTS client CASCADE");
        w.exec("CREATE TABLE client ("
            "id SERIAL PRIMARY KEY, "
            "first_name VARCHAR(60) NOT NULL, "
            "last_name VARCHAR(60) NOT NULL, "
            "email VARCHAR(100) NOT NULL UNIQUE)");
        w.exec("CREATE TABLE phone ("
            "id SERIAL PRIMARY KEY, "
            "client_id INTEGER NOT NULL REFERENCES client(id) ON DELETE CASCADE, "
            "phone VARCHAR(20) NOT NULL)");
        w.commit();
    }

    // 2. Добавление нового клиента (телефоны передаются списком, может быть пусто)
    int add_client(const std::string& first_name,
        const std::string& last_name,
        const std::string& email,
        const std::vector<std::string>& phones = {}) {
        pqxx::work w(conn_);
        pqxx::row r = w.exec1(
            "INSERT INTO client (first_name, last_name, email) VALUES ("
            + w.quote(first_name) + ", " + w.quote(last_name) + ", "
            + w.quote(email) + ") RETURNING id");
        int client_id = r[0].as<int>();
        for (const auto& p : phones) {
            w.exec("INSERT INTO phone (client_id, phone) VALUES ("
                + std::to_string(client_id) + ", " + w.quote(p) + ")");
        }
        w.commit();
        return client_id;
    }

    // 3. Добавление телефона существующему клиенту
    void add_phone(int client_id, const std::string& phone) {
        pqxx::work w(conn_);
        w.exec("INSERT INTO phone (client_id, phone) VALUES ("
            + std::to_string(client_id) + ", " + w.quote(phone) + ")");
        w.commit();
    }

    // 4. Изменение данных клиента (передаётся только то, что меняем)
    void update_client(int client_id,
        std::optional<std::string> first_name,
        std::optional<std::string> last_name,
        std::optional<std::string> email) {
        pqxx::work w(conn_);
        std::vector<std::string> sets;
        if (first_name) sets.push_back("first_name = " + w.quote(*first_name));
        if (last_name)  sets.push_back("last_name = " + w.quote(*last_name));
        if (email)      sets.push_back("email = " + w.quote(*email));
        if (sets.empty()) return;
        w.exec("UPDATE client SET " + pqxx::separate(sets, ", ")
            + " WHERE id = " + std::to_string(client_id));
        w.commit();
    }

    // 5. Удаление телефона у клиента
    void delete_phone(int client_id, const std::string& phone) {
        pqxx::work w(conn_);
        w.exec("DELETE FROM phone WHERE client_id = "
            + std::to_string(client_id)
            + " AND phone = " + w.quote(phone));
        w.commit();
    }

    // 6. Удаление клиента
    void delete_client(int client_id) {
        pqxx::work w(conn_);
        w.exec("DELETE FROM client WHERE id = " + std::to_string(client_id));
        w.commit();
    }

    // 7. Поиск по имени, фамилии, email или телефону
    std::vector<Client> find_client(const std::string& search) {
        pqxx::work w(conn_);
        pqxx::result r = w.exec(
            "SELECT DISTINCT c.id, c.first_name, c.last_name, c.email "
            "FROM client c "
            "LEFT JOIN phone p ON p.client_id = c.id "
            "WHERE c.first_name ILIKE " + w.quote("%" + search + "%") +
            " OR c.last_name ILIKE " + w.quote("%" + search + "%") +
            " OR c.email ILIKE " + w.quote("%" + search + "%") +
            " OR p.phone = " + w.quote(search));

        std::vector<Client> clients;
        for (const auto& row : r) {
            Client c{ row[0].as<int>(), row[1].as<std::string>(),
                     row[2].as<std::string>(), row[3].as<std::string>(),{} };
            pqxx::result pr = w.exec(
                "SELECT phone FROM phone WHERE client_id = "
                + std::to_string(c.id) + " ORDER BY id");
            for (const auto& prow : pr) c.phones.push_back(prow[0].as<std::string>());
            clients.push_back(std::move(c));
        }
        w.commit();
        return clients;
    }

private:
    pqxx::connection conn_;
};
int main() {
    try {
        ClientManager manager("host=localhost port=5432 dbname=clients_db "
            "user=postgres password=ваш_пароль");

        manager.create_tables();

        // Добавляем клиентов (один без телефона)
        int ivan = manager.add_client("Иван", "Петров", "ivan@mail.ru", { "+7-911-111-11-11" });
        manager.add_client("Мария", "Смирнова", "maria@mail.ru");
        int oleg = manager.add_client("Олег", "Иванов", "oleg@mail.ru",
            { "+7-900-222-22-22", "+7-900-333-33-33" });

        // Добавляем телефон существующему клиенту
        manager.add_phone(ivan, "+7-911-444-44-44");

        // Меняем email Марии
        manager.update_client(2, std::nullopt, std::nullopt, std::string("maria_new@mail.ru"));

        // Удаляем телефон у Олега
        manager.delete_phone(oleg, "+7-900-333-33-33");

        // Поиск по телефону
        for (const auto& c : manager.find_client("+7-911-111-11-11")) {
            std::cout << c.id << " " << c.first_name << " " << c.last_name
                << " (" << c.email << ") [";
            for (size_t i = 0; i < c.phones.size(); ++i) {
                if (i) std::cout << ", ";
                std::cout << c.phones[i];
            }
            std::cout << "]\n";
        }

        // Поиск по фамилии
        std::cout << "---- Поиск 'Иванов':\n";
        for (const auto& c : manager.find_client("Иванов")) {
            std::cout << c.first_name << " " << c.last_name << "\n";
        }

        // Удаляем клиента
        manager.delete_client(ivan);
        std::cout << "Клиент Иван удалён (вместе с его телефонами).\n";
    }
    catch (const std::exception& e) {
        std::cerr << "Ошибка: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
