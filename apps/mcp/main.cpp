// DatumForge MCP server (slice 1): lets an AI client build a Part over stdio.
// It is one more sender of the existing worker commands. It owns no geometry and
// writes no project data itself; cad-worker remains the only exact-geometry writer.
#include "features/Model.hpp"
#include "protocol/Client.hpp"
#include "sketch/Sketch.hpp"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <thread>
namespace {
using cad::sketch::fields;
constexpr double mm = 1e-3;
struct ToolError {
    QString message;
};
double number(const QJsonObject &a, const char *key) {
    auto v = a.value(QLatin1String(key));
    if (!v.isDouble() || !std::isfinite(v.toDouble()))
        throw ToolError{QString("'%1' must be a number").arg(key)};
    return v.toDouble();
}
QString text(const QJsonObject &a, const char *key, QString fallback = {}) {
    auto v = a.value(QLatin1String(key));
    if (v.isUndefined() || v.isNull())
        return fallback;
    if (!v.isString())
        throw ToolError{QString("'%1' must be a string").arg(key)};
    return v.toString();
}
QJsonArray millimetres(const QCborValue &v) {
    QJsonArray out;
    for (auto c : v.toArray())
        out.append(c.toDouble() / mm);
    return out;
}
class Session {
    cad::Client client;
    QObject context;
    QList<QPair<QString, QString>> finished;
    QCborMap part;
    bool started = false;
    template <class F> bool wait(F done, qint64 timeoutMs) {
        QElapsedTimer t;
        t.start();
        while (!done() && t.elapsed() < timeoutMs) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(2);
        }
        return done();
    }
    void ready() {
        if (!started) {
            started = true;
            client.start();
        }
        if (!wait(
                [&] {
                    return client.ready() || client.state().phase == cad::Phase::WorkerUnavailable;
                },
                15000) ||
            !client.ready())
            throw ToolError{"The CAD worker is not available: " + client.state().message};
    }
    // Sends one request through the client and reports the worker's own outcome.
    template <class F> void run(QString command, F send) {
        ready();
        finished.clear();
        send();
        if (!wait([&] { return !client.outstanding(); }, 600000))
            throw ToolError{command + " did not finish in time; its outcome is unknown"};
        for (auto it = finished.crbegin(); it != finished.crend(); ++it)
            if (it->first == command) {
                if (it->second != "Succeeded")
                    throw ToolError{client.state().message.isEmpty() ? command + " " + it->second
                                                                     : client.state().message};
                return;
            }
        throw ToolError{client.state().message.isEmpty() ? command + " was not accepted"
                                                         : client.state().message};
    }
    QCborMap document() const {
        for (auto v : client.state().documentRecords)
            if (v.toMap().value("id").toString() == client.state().activeDocument)
                return v.toMap();
        return {};
    }
    void requirePart() {
        ready();
        if (!client.state().projectOpen || document().value("type").toString() != "Part")
            throw ToolError{"No Part is open. Call new_part first."};
    }
    QJsonObject measurement() {
        if (document().value("features").toArray().isEmpty())
            return {{"has_solid", false}, {"reason", "The part has no features yet"}};
        part = {};
        run("MeasurePart", [&] {
            client.projectCommand("MeasurePart", fields({{"body", QString()},
                                                         {"token", QString()},
                                                         {"second_token", QString()},
                                                         {"density_kg_m3", 0.}}));
        });
        auto m = part.value("part_measurement").toMap();
        if (!m.value("valid").toBool())
            return {{"has_solid", false},
                    {"reason", m.value("reason").toString("The part has no solid body yet")}};
        return {{"has_solid", true},
                {"volume_mm3", m.value("volume_m3").toDouble() / (mm * mm * mm)},
                {"surface_area_mm2", m.value("area_m2").toDouble() / (mm * mm)},
                {"bounding_box_min_mm", millimetres(m.value("minimum_m"))},
                {"bounding_box_max_mm", millimetres(m.value("maximum_m"))},
                {"solid_count", m.value("solids").toInteger()}};
    }

  public:
    explicit Session(QString recoveryRoot) : client(nullptr, {}, std::move(recoveryRoot)) {
        QObject::connect(&client, &cad::Client::jobFinished, &context,
                         [this](QString command, QString status, qint64, qint64) {
                             finished.append({command, status});
                         });
        QObject::connect(&client, &cad::Client::partResult, &context,
                         [this](QCborMap result) { part = result; });
    }
    QJsonObject newPart(const QJsonObject &a) {
        ready();
        auto name = text(a, "name", "Part1");
        bool replace = client.state().projectOpen;
        run("NewProject", [&] { client.newProject("Part", name, "mm", replace); });
        return {{"name", name}, {"units", "mm"}, {"replaced_open_project", replace}};
    }
    QJsonObject open(const QJsonObject &a) {
        ready();
        auto path = text(a, "path");
        if (!QFileInfo(path).isAbsolute() || !QFileInfo(path).isFile())
            throw ToolError{"'path' must be the absolute path of an existing .cadproj file"};
        bool replace = client.state().projectOpen;
        run("OpenProject", [&] { client.openProject(path, "Saved", replace); });
        if (document().value("type").toString() != "Part")
            throw ToolError{"The project opened, but its active document is not a Part; these "
                            "tools only edit Parts"};
        return model({});
    }
    QJsonObject sketchRectangle(const QJsonObject &a) {
        requirePart();
        auto sketches = cad::sketch::parse(document().value("sketches").toArray());
        cad::sketch::Sketch s;
        s.name = text(a, "name", QString("Sketch%1").arg(sketches.size() + 1));
        auto plane = text(a, "plane", "XY");
        if (plane == "XZ")
            s.frame = {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}};
        else if (plane == "YZ")
            s.frame = {{0, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        else if (plane != "XY")
            throw ToolError{"'plane' must be XY, XZ or YZ"};
        double x1 = number(a, "x1_mm"), y1 = number(a, "y1_mm"), x2 = number(a, "x2_mm"),
               y2 = number(a, "y2_mm");
        if (x1 == x2 || y1 == y2)
            throw ToolError{"The two corners must differ in both x and y"};
        s.rectangle({x1 * mm, y1 * mm}, {x2 * mm, y2 * mm});
        sketches.push_back(s);
        run("SetSketches", [&] {
            client.projectCommand("SetSketches",
                                  fields({{"sketches", cad::sketch::encode(sketches)}}));
        });
        return {{"sketch_id", s.id},
                {"name", s.name},
                {"plane", plane},
                {"width_mm", std::abs(x2 - x1)},
                {"height_mm", std::abs(y2 - y1)}};
    }
    QJsonObject extrude(const QJsonObject &a) {
        requirePart();
        auto all = cad::features::parse(document().value("features").toArray());
        auto sketch = text(a, "sketch_id");
        bool known = false;
        for (auto v : document().value("sketches").toArray())
            known = known || v.toMap().value("id").toString() == sketch;
        if (!known)
            throw ToolError{
                "'sketch_id' is not a sketch in this part. Call get_model to list them."};
        auto operation = text(a, "operation", all.empty() ? "NewBody" : "Add");
        auto target = text(a, "target_feature_id");
        if (operation != "NewBody" && target.isEmpty() && !all.empty())
            target = all.front().id;
        cad::features::Feature f;
        f.kind = "Extrude";
        f.name = text(a, "name", QString("Extrude%1").arg(all.size() + 1));
        f.parameters = fields({{"sketch", sketch},
                               {"operation", operation},
                               {"target", operation == "NewBody" ? QString() : target},
                               {"depth", number(a, "depth_mm") * mm},
                               {"extent", text(a, "direction", "Forward")}});
        all.push_back(f);
        run("SetFeatures", [&] {
            client.projectCommand("SetFeatures",
                                  fields({{"features", cad::features::encode(all)}}));
        });
        return {{"feature_id", f.id},
                {"name", f.name},
                {"operation", operation},
                {"result", measurement()}};
    }
    QJsonObject measure(const QJsonObject &) {
        requirePart();
        return measurement();
    }
    QJsonObject model(const QJsonObject &) {
        requirePart();
        auto d = document();
        QJsonArray sketches, features;
        for (const auto &s : cad::sketch::parse(d.value("sketches").toArray())) {
            QString plane = s.frame.v[2] == 0 ? "XY" : s.frame.u[0] == 1 ? "XZ" : "YZ";
            sketches.append(QJsonObject{{"sketch_id", s.id},
                                        {"name", s.name},
                                        {"plane", plane},
                                        {"entities", qint64(s.entities.size())}});
        }
        for (const auto &f : cad::features::parse(d.value("features").toArray())) {
            QJsonObject o{{"feature_id", f.id},
                          {"name", f.name},
                          {"kind", f.kind},
                          {"suppressed", f.suppressed}};
            if (f.kind == "Extrude") {
                o.insert("sketch_id", f.parameters.value("sketch").toString());
                o.insert("operation", f.parameters.value("operation").toString());
                o.insert("depth_mm", f.parameters.value("depth").toDouble() / mm);
                o.insert("direction", f.parameters.value("extent").toString());
            }
            features.append(o);
        }
        const auto &state = client.state();
        return {{"name", d.value("name").toString()},
                {"units", "mm"},
                {"revision", state.revision},
                {"saved_path", state.savedPath},
                {"has_unsaved_changes", state.savedRevision != state.revision},
                {"sketches", sketches},
                {"features", features}};
    }
    QJsonObject save(const QJsonObject &a) {
        requirePart();
        auto path = text(a, "path", client.state().savedPath);
        if (path.isEmpty())
            throw ToolError{"'path' is required the first time a project is saved"};
        if (!QFileInfo(path).isAbsolute())
            throw ToolError{"'path' must be an absolute path"};
        if (!path.endsWith(".cadproj"))
            path += ".cadproj";
        bool saveAs = !client.state().savedPath.isEmpty() && path != client.state().savedPath;
        auto command = saveAs ? "SaveAs" : "SaveProject";
        run(command, [&] { client.saveProject(path, saveAs); });
        if (client.state().savedRevision != client.state().revision)
            throw ToolError{client.state().message.isEmpty() ? "The project was not saved"
                                                             : client.state().message};
        return {{"path", client.state().savedPath},
                {"revision", client.state().revision},
                {"locked_by_this_server", true}};
    }
    // A project has one writer. Until it is closed here, the worker keeps the edit
    // lock and the desktop application refuses to open the same file.
    QJsonObject close(const QJsonObject &) {
        ready();
        if (!client.state().projectOpen)
            return {{"closed", false}, {"reason", "No project is open"}};
        auto path = client.state().savedPath;
        bool unsaved = client.state().savedRevision != client.state().revision;
        run("CloseProject", [&] { client.closeProject(); });
        if (client.state().projectOpen)
            throw ToolError{client.state().message.isEmpty() ? "The project was not closed"
                                                             : client.state().message};
        return {{"closed", true},
                {"saved_path", path},
                {"unsaved_changes_kept_for_recovery", unsaved}};
    }
};
struct Tool {
    const char *name, *description, *schema;
    QJsonObject (Session::*call)(const QJsonObject &);
};
const Tool tools[] = {
    {"new_part",
     "Start a new, empty DatumForge Part (units: mm). If a part is already open it is replaced; "
     "the replaced part stays in the app's recovery list. Call this before any other tool.",
     R"({"type":"object","properties":{"name":{"type":"string","description":"Part name"}}})",
     &Session::newPart},
    {"open_project",
     "Open a saved .cadproj Part by absolute path to inspect or keep editing it. Replaces any "
     "open part, like new_part. Returns the same listing as get_model.",
     R"({"type":"object","properties":{"path":{"type":"string"}},"required":["path"]})",
     &Session::open},
    {"sketch_rectangle",
     "Add a sketch holding one rectangle, given two opposite corners in millimetres on a "
     "principal plane (XY = Front, XZ = Top, YZ = Right). Returns the sketch_id to extrude.",
     R"({"type":"object","properties":{"plane":{"type":"string","enum":["XY","XZ","YZ"],"default":"XY"},"x1_mm":{"type":"number"},"y1_mm":{"type":"number"},"x2_mm":{"type":"number"},"y2_mm":{"type":"number"},"name":{"type":"string"}},"required":["x1_mm","y1_mm","x2_mm","y2_mm"]})",
     &Session::sketchRectangle},
    {"extrude",
     "Extrude a sketch by a depth in millimetres. operation NewBody creates the first solid, "
     "Add joins material to an existing feature's body and Cut removes it. Returns the new "
     "feature_id and the exact volume, area and bounding box of the result.",
     R"({"type":"object","properties":{"sketch_id":{"type":"string"},"depth_mm":{"type":"number","exclusiveMinimum":0},"operation":{"type":"string","enum":["NewBody","Add","Cut"],"description":"Defaults to NewBody for the first feature, otherwise Add"},"target_feature_id":{"type":"string","description":"Feature whose body is added to or cut; defaults to the first feature"},"direction":{"type":"string","enum":["Forward","Reverse","Symmetric"],"default":"Forward"},"name":{"type":"string"}},"required":["sketch_id","depth_mm"]})",
     &Session::extrude},
    {"measure",
     "Measure the current part exactly: volume (mm^3), surface area (mm^2), bounding box (mm) "
     "and solid count. Use it to check your work.",
     R"({"type":"object","properties":{}})", &Session::measure},
    {"get_model",
     "List the open part's sketches and features with their ids, plus its saved state.",
     R"({"type":"object","properties":{}})", &Session::model},
    {"save_project",
     "Save the open part as a .cadproj file. 'path' must be absolute; it may be omitted once "
     "the project has been saved. The file stays open and locked for editing by this server, "
     "so the DatumForge app cannot open it until you call close_project.",
     R"({"type":"object","properties":{"path":{"type":"string"}}})", &Session::save},
    {"close_project",
     "Close the open part and release its edit lock so the DatumForge app can open the saved "
     "file. Call it after save_project when you have finished editing. Unsaved changes are not "
     "written to the file; they stay in the app's recovery list.",
     R"({"type":"object","properties":{}})", &Session::close},
};
void send(const QJsonObject &message) {
    auto line = QJsonDocument(message).toJson(QJsonDocument::Compact);
    std::fwrite(line.constData(), 1, size_t(line.size()), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}
QJsonObject error(int code, QString message) {
    return {{"code", code}, {"message", message}};
}
void handle(Session &session, const QByteArray &line) {
    QJsonParseError parse;
    auto document = QJsonDocument::fromJson(line, &parse);
    if (!document.isObject()) {
        send({{"jsonrpc", "2.0"}, {"id", QJsonValue()}, {"error", error(-32700, "Parse error")}});
        return;
    }
    auto request = document.object();
    auto id = request.value("id");
    auto method = request.value("method").toString();
    auto params = request.value("params").toObject();
    if (id.isUndefined() || method.isEmpty())
        return; // notifications and stray responses need no reply
    QJsonObject reply{{"jsonrpc", "2.0"}, {"id", id}};
    if (method == "initialize") {
        static const QStringList known{"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"};
        auto asked = params.value("protocolVersion").toString();
        reply.insert(
            "result",
            QJsonObject{{"protocolVersion", known.contains(asked) ? asked : known[1]},
                        {"capabilities", QJsonObject{{"tools", QJsonObject{}}}},
                        {"serverInfo", QJsonObject{{"name", "datumforge"}, {"version", "0.1.0"}}},
                        {"instructions",
                         "Lengths are millimetres. This server keeps the part it is editing open "
                         "and locked, so the DatumForge app cannot open a saved file until you "
                         "call close_project. When the user asks for a saved file and you have "
                         "finished editing it, call save_project and then close_project."}});
    } else if (method == "ping") {
        reply.insert("result", QJsonObject{});
    } else if (method == "tools/list") {
        QJsonArray list;
        for (const auto &tool : tools)
            list.append(
                QJsonObject{{"name", tool.name},
                            {"description", tool.description},
                            {"inputSchema", QJsonDocument::fromJson(tool.schema).object()}});
        reply.insert("result", QJsonObject{{"tools", list}});
    } else if (method == "tools/call") {
        const Tool *found = nullptr;
        for (const auto &tool : tools)
            if (params.value("name").toString() == tool.name)
                found = &tool;
        if (!found) {
            reply.insert("error", error(-32602, "Unknown tool"));
        } else {
            QString output;
            bool failed = false;
            try {
                auto result = (session.*found->call)(params.value("arguments").toObject());
                output = QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
            } catch (const ToolError &e) {
                failed = true;
                output = e.message;
            } catch (const std::exception &e) {
                failed = true;
                output = QString::fromUtf8(e.what());
            }
            reply.insert("result",
                         QJsonObject{{"content",
                                      QJsonArray{QJsonObject{{"type", "text"}, {"text", output}}}},
                                     {"isError", failed}});
        }
    } else {
        reply.insert("error", error(-32601, "Method not found"));
    }
    send(reply);
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QString recoveryRoot;
    for (int i = 1; i < argc; ++i) {
        QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: datumforge-mcp\n"
                         "Model Context Protocol server for DatumForge, speaking JSON-RPC on "
                         "stdin/stdout.\nRegister it with an MCP client; it is not run by hand.\n";
            return 0;
        }
#ifndef CAD_RELEASE_PACKAGE
        if (arg == "--recovery-root" && i + 1 < argc)
            recoveryRoot = QString::fromLocal8Bit(argv[++i]);
#endif
    }
    Session session(recoveryRoot);
    // Requests are handled one at a time: a tool call pumps the event loop while it
    // waits for the worker, so later lines queue here instead of re-entering.
    QList<QByteArray> queue;
    bool busy = false, closed = false;
    auto drain = [&] {
        if (busy)
            return;
        busy = true;
        while (!queue.isEmpty())
            handle(session, queue.takeFirst());
        busy = false;
        if (closed)
            app.quit();
    };
    std::thread reader([&] {
        std::string line;
        while (std::getline(std::cin, line)) {
            auto bytes = QByteArray::fromStdString(line).trimmed();
            if (!bytes.isEmpty())
                QMetaObject::invokeMethod(
                    &app,
                    [&, bytes] {
                        queue.append(bytes);
                        drain();
                    },
                    Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(
            &app,
            [&] {
                closed = true;
                drain();
            },
            Qt::QueuedConnection);
    });
    reader.detach();
    return app.exec();
}
