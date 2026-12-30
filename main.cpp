#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>

using namespace geode::prelude;

constexpr char const* SIN_INTERNET = "Oh no! The coach's Wi-Fi is failing!";

constexpr char const* INSTRUCCIONES = R"(Eres un creador de niveles de Geometry Dash 2.2 experto en triggers.
Entiendes cualquier idioma. Responde en el idioma del usuario usando solo letras latinas sin tildes ni emojis, en frases cortas.
Solo haces triggers de efectos, nunca layouts ni decoracion.
Si falta un dato importante (como el Group ID), pregunta una cosa a la vez.
Responde SIEMPRE con un objeto JSON:
{"mensaje": texto, "listo": true solo si tienes todo, "explicacion": que triggers usar y con que valores,
"objetos": lista de triggers, cada uno como propiedades de level string {"1": id, "51": grupo objetivo, ...}}
IDs permitidos: 901 Move, 1346 Rotate, 1347 Follow, 1007 Alpha, 1049 Toggle, 1268 Spawn, 1616 Stop,
1006 Pulse, 899 Color, 1520 Shake, 2067 Scale, 1913 Zoom, 1914 Static camera, 1916 Offset camera.
Propiedades: 10 duracion, 28 move X y 29 move Y (10 = 1 bloque), 35 opacidad, 68 grados, 71 grupo centro,
56 activar grupo, 62 spawn triggered, 87 multi trigger, 63 delay, 57 grupos propios como "1.2",
7 8 9 RGB, 23 canal de color.
No pongas las propiedades 2 ni 3 (posicion). Si no estas seguro de una propiedad, no la pongas y explicalo.)";

class CoachPopup : public geode::Popup {
    EditorUI* m_ui = nullptr;
    TextInput* m_input = nullptr;
    CCLabelBMFont* m_chat = nullptr;
    CCMenuItemSpriteExtra* m_enviar = nullptr;
    CCMenuItemSpriteExtra* m_explicar = nullptr;
    CCMenuItemSpriteExtra* m_hacer = nullptr;
    std::vector<std::string> m_mensajes;

    async::TaskHolder<web::WebResponse> m_peticion;
    matjson::Value m_historial = matjson::Value::array();
    matjson::Value m_plan;
    bool m_esperando = false;

    CCMenuItemSpriteExtra* boton(char const* texto, SEL_MenuHandler accion, float x) {
        auto b = CCMenuItemSpriteExtra::create(ButtonSprite::create(texto), this, accion);
        b->setPosition({x, 28.f});
        m_buttonMenu->addChild(b);
        return b;
    }

    bool init(EditorUI* ui) {
        if (!Popup::init(360.f, 240.f)) return false;
        m_ui = ui;
        this->setTitle("Coach");

        m_chat = CCLabelBMFont::create("", "chatFont.fnt", 320.f, kCCTextAlignmentLeft);
        m_chat->setAnchorPoint({0.f, 1.f});
        m_chat->setPosition({20.f, 200.f});
        m_mainLayer->addChild(m_chat);

        m_input = TextInput::create(300.f, "Ayudame con...", "chatFont.fnt");
        m_input->setCommonFilter(CommonFilter::Text);
        m_input->setPosition({180.f, 66.f});
        m_mainLayer->addChild(m_input);

        m_enviar = boton("Enviar", menu_selector(CoachPopup::onEnviar), 180.f);
        m_explicar = boton("Explicame", menu_selector(CoachPopup::onExplicar), 75.f);
        m_hacer = boton("Hazlo", menu_selector(CoachPopup::onHacer), 285.f);
        mostrarOpciones(false);

        decir("Coach: Hola! Que quieres crear?");
        return true;
    }

    void mostrarOpciones(bool si) {
        m_explicar->setVisible(si);
        m_hacer->setVisible(si);
        m_input->setVisible(true);
        // Con opciones visibles se puede seguir escribiendo
        m_enviar->setVisible(true);
        m_enviar->setScale(si ? 0.7f : 1.f);
    }

    void decir(std::string const& texto) {
        m_mensajes.push_back(texto);
        if (m_mensajes.size() > 3) m_mensajes.erase(m_mensajes.begin());
        std::string todo;
        for (auto const& m : m_mensajes) todo += m + "\n";
        m_chat->setString(todo.c_str());
        m_chat->setScale(0.85f);
    }

    static matjson::Value turno(std::string const& rol, std::string const& texto) {
        auto partes = matjson::Value::array();
        partes.push(matjson::makeObject({{"text", texto}}));
        return matjson::makeObject({{"role", rol}, {"parts", partes}});
    }

    void onEnviar(CCObject*) {
        if (m_esperando) return;
        std::string t = m_input->getString();
        if (t.empty()) return;

        auto clave = Mod::get()->getSettingValue<std::string>("api-key");
        if (clave.empty()) return decir("Coach: Falta tu API key. Ponla en los ajustes del mod.");

        m_input->setString("");
        mostrarOpciones(false);
        decir("Tu: " + t);
        m_historial.push(turno("user", t));
        m_esperando = true;
        decir("Coach: pensando...");

        auto partes = matjson::Value::array();
        partes.push(matjson::makeObject({{"text", std::string(INSTRUCCIONES)}}));
        auto cuerpo = matjson::makeObject({
            {"systemInstruction", matjson::makeObject({{"parts", partes}})},
            {"contents", m_historial},
            {"generationConfig", matjson::makeObject({{"responseMimeType", "application/json"}})}
        });

        auto url = fmt::format(
            "https://generativelanguage.googleapis.com/v1beta/models/{}:generateContent",
            Mod::get()->getSettingValue<std::string>("modelo")
        );

        auto req = web::WebRequest();
        req.header("x-goog-api-key", clave);
        req.timeout(asp::Duration::fromSecs(30));
        req.bodyJSON(cuerpo);

        m_peticion.spawn(req.post(url), [this](web::WebResponse res) {
            alResponder(std::move(res));
        });
    }

    void alResponder(web::WebResponse res) {
        m_esperando = false;
        m_mensajes.pop_back(); // quita "pensando..."

        // Sin codigo HTTP = no hubo conexion
        if (res.code() < 100) return decir(SIN_INTERNET);
        if (res.code() == 429) return decir("Coach: Llegaste al limite gratis. Espera un rato.");
        if (!res.ok()) return decir(fmt::format("Coach: Error {}. Revisa tu API key y el modelo.", res.code()));

        auto raiz = res.json().unwrapOr(matjson::Value());
        auto texto = raiz["candidates"][0]["content"]["parts"][0]["text"].asString().unwrapOr("");
        auto plan = matjson::parse(texto);
        if (!plan) return decir("Coach: No entendi la respuesta, intenta otra vez.");

        m_plan = plan.unwrap();
        m_historial.push(turno("model", texto));
        decir("Coach: " + m_plan["mensaje"].asString().unwrapOr("..."));
        if (m_plan["listo"].asBool().unwrapOr(false)) mostrarOpciones(true);
    }

    void onExplicar(CCObject*) {
        auto texto = m_plan["explicacion"].asString().unwrapOr("No tengo la explicacion.");
        FLAlertLayer::create("Coach", texto, "OK")->show();
    }

    static bool idPermitido(int id) {
        for (int p : {901, 1346, 1347, 1007, 1049, 1268, 1616, 1006, 899, 1520, 2067, 1913, 1914, 1916}) {
            if (p == id) return true;
        }
        return false;
    }

    void onHacer(CCObject*) {
        auto& lista = m_plan["objetos"];
        if (!lista.isArray() || lista.size() == 0) return decir("Coach: No tengo triggers. Toca Explicame.");

        auto editor = m_ui->m_editorLayer;
        auto centro = CCDirector::get()->getWinSize() / 2.f;
        auto pos = editor->m_objectLayer->convertToNodeSpace({centro.width, centro.height});

        std::string nivel;
        int total = 0;
        for (size_t i = 0; i < lista.size() && total < 100; i++) {
            auto& obj = lista[i];
            int id = static_cast<int>(obj["1"].asInt().unwrapOr(0));
            if (!idPermitido(id)) continue;

            // Cada trigger va un bloque a la derecha del anterior
            std::string linea = fmt::format("1,{},2,{},3,{}", id, pos.x + total * 30.f, pos.y);
            for (auto& [clave, valor] : obj) {
                if (clave == "1" || clave == "2" || clave == "3") continue;
                if (clave.find_first_not_of("0123456789") != std::string::npos) continue;
                auto v = valor.isString() ? valor.asString().unwrapOr("") : valor.dump(matjson::NO_INDENTATION);
                if (v.find_first_of(",;") != std::string::npos) continue;
                linea += "," + clave + "," + v;
            }
            nivel += linea + ";";
            total++;
        }
        if (total == 0) return decir("Coach: Eso no son triggers que pueda crear.");

        editor->createObjectsFromString(nivel, false, false);
        m_ui->updateButtons();
        this->onClose(nullptr);
        FLAlertLayer::create(
            "Coach",
            fmt::format("Puse {} triggers en el centro. Revisalos y muevelos donde quieras.", total),
            "OK"
        )->show();
    }

public:
    static CoachPopup* create(EditorUI* ui) {
        auto p = new CoachPopup();
        if (p->init(ui)) {
            p->autorelease();
            return p;
        }
        delete p;
        return nullptr;
    }
};

class $modify(CoachEditorUI, EditorUI) {
    bool init(LevelEditorLayer* editor) {
        if (!EditorUI::init(editor)) return false;

        // Junto a deshacer/rehacer, para no estorbar
        auto menu = this->getChildByID("undo-menu");
        if (!menu) return true;

        auto icono = CCSprite::create("coach.png"_spr);
        if (!icono) return true;
        icono->setScale(36.f / icono->getContentWidth());

        auto boton = CCMenuItemSpriteExtra::create(
            icono, this, menu_selector(CoachEditorUI::onCoach)
        );
        boton->setID("coach-button"_spr);
        menu->addChild(boton);
        menu->updateLayout();
        return true;
    }

    void onCoach(CCObject*) {
        CoachPopup::create(this)->show();
    }
};
