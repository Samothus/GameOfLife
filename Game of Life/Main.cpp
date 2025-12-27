#include <iostream>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <string>
#include <algorithm>

#include "tinyfiledialogs/tinyfiledialogs.h"
#include <glad/glad.h>
#include <GLFW/glfw3.h>

// ==================== CONFIG ====================

const int CHUNK_SIZE = 64;
float CELL_SIZE = 0.01f;
constexpr double STEP_DELAY_BASE = 0.02;
double STEP_DELAY = STEP_DELAY_BASE;
const float ZOOM_SPEED = 1.15f;
const int GRID_MAJOR_STEP = 8;
const float GRID_THICKNESS = 0.0001f;

// EDIT MODE
bool editMode = false;

// ==================== SHADERS ====================

const char* vertexShaderSource =
"#version 330 core\n"
"layout (location = 0) in vec2 aPos;\n"
"layout (location = 1) in vec2 aOffset;\n"
"uniform float cellSize;\n"
"uniform vec2 cameraOffset;\n"
"uniform float aspect;\n"
"void main()\n"
"{\n"
"   vec2 pos = vec2(aPos.x * cellSize / aspect, aPos.y * cellSize) + aOffset + cameraOffset;\n"
"   gl_Position = vec4(pos, 0.0, 1.0);\n"
"}\0";

const char* fragmentShaderSource =
"#version 330 core\n"
"out vec4 FragColor;\n"
"void main()\n"
"{\n"
"   FragColor = vec4(0.2, 0.9, 0.3, 1.0);\n"
"}\n\0";

// Grid shaders
const char* gridVertexShader =
"#version 330 core\n"
"layout(location=0) in vec2 aPos;\n"
"void main() { gl_Position = vec4(aPos, 0.0, 1.0); }\0";

const char* gridFragmentShader =
"#version 330 core\n"
"uniform vec3 gridColor;\n"
"uniform float gridAlpha;\n"
"out vec4 FragColor;\n"
"void main() {\n"
"    FragColor = vec4(gridColor, gridAlpha);\n"
"}\0";



// ==================== CHUNK SYSTEM ====================

struct Chunk { bool cells[CHUNK_SIZE][CHUNK_SIZE]{}; };

struct ChunkCoord {
    int x, y;
    bool operator==(const ChunkCoord& o) const { return x == o.x && y == o.y; }
};

struct ChunkHash {
    size_t operator()(const ChunkCoord& c) const {
        return std::hash<long long>()((static_cast<long long>(c.x) << 32) ^ c.y);
    }
};

std::unordered_map<ChunkCoord, Chunk*, ChunkHash> world;

// ==================== HELPERS ====================

int floorDiv(int a, int b) { int r = a / b; if ((a ^ b) < 0 && a % b) r--; return r; }
int mod(int a, int b) { int m = a % b; if (m < 0) m += b; return m; }

Chunk* getChunk(int cx, int cy) {
    ChunkCoord key{ cx, cy };
    auto it = world.find(key);
    if (it != world.end()) return it->second;
    Chunk* c = new Chunk(); world[key] = c; return c;
}

bool getCell(int x, int y) {
    int cx = floorDiv(x, CHUNK_SIZE);
    int cy = floorDiv(y, CHUNK_SIZE);
    int lx = mod(x, CHUNK_SIZE);
    int ly = mod(y, CHUNK_SIZE);
    auto it = world.find({ cx, cy });
    if (it == world.end()) return false;
    return it->second->cells[ly][lx];
}

// ==================== GAME OF LIFE ====================

struct CellCoord { int x, y; bool operator==(const CellCoord& o) const { return x == o.x && y == o.y; } };
struct CellHash { size_t operator()(const CellCoord& c) const { return std::hash<long long>()((static_cast<long long>(c.x) << 32) ^ c.y); } };

void clearWorld() {
    for (auto& it : world)
        delete it.second;
    world.clear();
}

void resetWorld() {
    clearWorld();

    srand((unsigned)time(0));
    for (int y = -16; y < 16; y++)
        for (int x = -16; x < 16; x++)
            if (rand() % 2)
                getChunk(0, 0)->cells[y + 16][x + 16] = true;
}

void updateGame() {
    std::unordered_set<CellCoord, CellHash> candidates;

    for (auto& kv : world) {
        ChunkCoord coord = kv.first;
        Chunk* chunk = kv.second;
        for (int y = 0; y < CHUNK_SIZE; y++)
            for (int x = 0; x < CHUNK_SIZE; x++)
                if (chunk->cells[y][x]) {
                    int gx = coord.x * CHUNK_SIZE + x;
                    int gy = coord.y * CHUNK_SIZE + y;
                    for (int dy = -1; dy <= 1; dy++)
                        for (int dx = -1; dx <= 1; dx++)
                            candidates.insert({ gx + dx, gy + dy });
                }
    }

    std::unordered_set<CellCoord, CellHash> nextAlive;

    for (auto& c : candidates) {
        int neighbors = 0;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
                if (dx || dy) neighbors += getCell(c.x + dx, c.y + dy);

        bool alive = getCell(c.x, c.y);
        if ((alive && (neighbors == 2 || neighbors == 3)) || (!alive && neighbors == 3))
            nextAlive.insert(c);
    }

    for (auto& it : world) delete it.second;
    world.clear();

    for (auto& c : nextAlive) {
        int cx = floorDiv(c.x, CHUNK_SIZE);
        int cy = floorDiv(c.y, CHUNK_SIZE);
        getChunk(cx, cy)->cells[mod(c.y, CHUNK_SIZE)][mod(c.x, CHUNK_SIZE)] = true;
    }
}

// ==================== CAMERA ====================

struct Camera {
    float x = 0, y = 0;
    bool dragging = false;
    double lastX = 0, lastY = 0;
    double startX = 0, startY = 0;
} camera;

// ==================== INPUT ====================

// Hilfsstruktur für gespeicherte Zellen
struct SavedCells {
    std::vector<std::pair<int, int>> cells;
    int minX, minY;
};

SavedCells lastSaved;

// ==================== MOUSE CALLBACK ====================
void mouseButtonCallback(GLFWwindow* window, int button, int action, int mods) {
    double mx, my;
    glfwGetCursorPos(window, &mx, &my);

    if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS) {
        camera.dragging = true;
        camera.lastX = mx;
        camera.lastY = my;
        camera.startX = mx;
        camera.startY = my;

        if (editMode) {
            int w, h;
            glfwGetWindowSize(window, &w, &h);
            float aspect = float(w) / h;

            float ndcX = (mx / w) * 2.0f - 1.0f;
            float ndcY = 1.0f - (my / h) * 2.0f;

            float worldX = ndcX * aspect - camera.x * aspect;
            float worldY = ndcY - camera.y;

            int cellX = int(floor((worldX + 1.0f) / CELL_SIZE));
            int cellY = int(floor((worldY + 1.0f) / CELL_SIZE));

            // ===== Speichern mit S + Klick =====
            if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) {
                const char* saveFile = tinyfd_saveFileDialog(
                    "Save Cells", "Pattern1", 0, nullptr, "Game of Life Pattern"
                );
                if (saveFile) {
                    lastSaved.cells.clear();
                    int minX = INT_MAX, minY = INT_MAX;

                    for (auto& kv : world) {
                        ChunkCoord c = kv.first;
                        Chunk* ch = kv.second;
                        for (int y = 0; y < CHUNK_SIZE; y++)
                            for (int x = 0; x < CHUNK_SIZE; x++)
                                if (ch->cells[y][x]) {
                                    int gx = c.x * CHUNK_SIZE + x;
                                    int gy = c.y * CHUNK_SIZE + y;
                                    lastSaved.cells.emplace_back(gx, gy);
                                    minX = std::min(minX, gx);
                                    minY = std::min(minY, gy);
                                }
                    }

                    lastSaved.minX = minX;
                    lastSaved.minY = minY;

                    std::ofstream out(saveFile, std::ios::binary);
                    int count = lastSaved.cells.size();
                    out.write((char*)&count, sizeof(int));
                    for (auto& p : lastSaved.cells) {
                        int rx = p.first - cellX; // relativ zur geklickten Zelle
                        int ry = p.second - cellY;
                        out.write((char*)&rx, sizeof(int));
                        out.write((char*)&ry, sizeof(int));
                    }
                    out.close();
                }

                glfwRestoreWindow(window);
                glfwFocusWindow(window);
            }

            // ===== Laden mit L + Klick =====
            else if (glfwGetKey(window, GLFW_KEY_L) == GLFW_PRESS) {
                const char* loadFile = tinyfd_openFileDialog(
                    "Load Cells", "Pattern1", 0, nullptr, "Game of Life Pattern", 0
                );
                if (loadFile) {
                    std::ifstream in(loadFile, std::ios::binary);
                    int count; in.read((char*)&count, sizeof(int));
                    for (int i = 0; i < count; i++) {
                        int rx, ry; in.read((char*)&rx, sizeof(int)); in.read((char*)&ry, sizeof(int));
                        int gx = cellX + rx; // Referenzpunkt = geklickte Zelle
                        int gy = cellY + ry;
                        Chunk* c = getChunk(floorDiv(gx, CHUNK_SIZE), floorDiv(gy, CHUNK_SIZE));
                        c->cells[mod(gy, CHUNK_SIZE)][mod(gx, CHUNK_SIZE)] = true;
                    }
                    in.close();
                }

                glfwRestoreWindow(window);
                glfwFocusWindow(window);
            }

            // ===== Normales Umschalten der Zelle =====
            else {
                Chunk* c = getChunk(floorDiv(cellX, CHUNK_SIZE), floorDiv(cellY, CHUNK_SIZE));
                int lx = mod(cellX, CHUNK_SIZE);
                int ly = mod(cellY, CHUNK_SIZE);
                c->cells[ly][lx] = !c->cells[ly][lx];
            }
        }
    }
    else if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_RELEASE) {
        camera.dragging = false;
    }
}

void cursorPosCallback(GLFWwindow* window, double xpos, double ypos) {
    if (camera.dragging) {
        double dx = xpos - camera.lastX;
        double dy = ypos - camera.lastY;
        camera.x += dx / 450.0;
        camera.y -= dy / 450.0;
        camera.lastX = xpos;
        camera.lastY = ypos;
    }
}

void keyCallback(GLFWwindow* window, int key, int, int action, int mods) {
    if (action != GLFW_PRESS) return;

    if (key == GLFW_KEY_C) {
        glfwSetWindowShouldClose(window, GLFW_TRUE);
    }

    if (key == GLFW_KEY_E) {
        editMode = !editMode;
        std::cout << (editMode ? "EDIT MODE\n" : "RUN MODE\n");
    }

    if (key == GLFW_KEY_R) {
        if (mods & GLFW_MOD_SHIFT) {
            clearWorld();
            std::cout << "WORLD CLEARED\n";
        }
        else {
            resetWorld();
            std::cout << "WORLD RESET (RANDOM)\n";
        }
    }

    if (key == GLFW_KEY_0)
    {
        STEP_DELAY = 1.0f;
    }
    else if (key > GLFW_KEY_0 && key <= GLFW_KEY_9) {
        STEP_DELAY = STEP_DELAY_BASE * (9 - (key - 48));
    }
}


// ==================== ZOOM ====================

void scrollCallback(GLFWwindow* window, double, double yoffset) {
    int w, h;
    glfwGetWindowSize(window, &w, &h);
    float aspect = float(w) / h;

    float old = CELL_SIZE;
    if (yoffset > 0) CELL_SIZE *= ZOOM_SPEED;
    else if (yoffset < 0) CELL_SIZE /= ZOOM_SPEED;

    float z = CELL_SIZE / old;
    camera.x = (1.0f - (1.0f - camera.x * aspect) * z) / aspect;
    camera.y = 1.0f - (1.0f - camera.y) * z;
}

// ==================== GRID DRAWING ====================

float gridFade(float cellSize, float start, float end) {
    float t = (cellSize - start) / (end - start);
    if (t < 0.0f) return 0.0f;
    if (t > 1.0f) return 1.0f;
    return t;
}

void drawGrid(float cellSize, float aspect, GLuint program) {
    // Visible NDC bounds
    float leftNDC = -1.0f - camera.x;
    float rightNDC = 1.0f - camera.x;
    float bottomNDC = -1.0f - camera.y;
    float topNDC = 1.0f - camera.y;

    int minCellX = (int)floor((leftNDC * aspect + 1.0f) / cellSize);
    int maxCellX = (int)ceil((rightNDC * aspect + 1.0f) / cellSize);
    int minCellY = (int)floor((bottomNDC + 1.0f) / cellSize);
    int maxCellY = (int)ceil((topNDC + 1.0f) / cellSize);

    std::vector<float> minorLines;
    std::vector<float> majorLines;

    auto push = [](std::vector<float>& v, float x1, float y1, float x2, float y2) {
        v.push_back(x1); v.push_back(y1);
        v.push_back(x2); v.push_back(y2);
        };

    // Vertical grid lines
    for (int x = minCellX; x <= maxCellX; x++) {
        float ndcX = (x * cellSize - 1.0f) / aspect + camera.x;
        bool major = (x % GRID_MAJOR_STEP == 0);
        auto& target = major ? majorLines : minorLines;
        push(target, ndcX, -1.0f, ndcX, 1.0f);
    }

    // Horizontal grid lines
    for (int y = minCellY; y <= maxCellY; y++) {
        float ndcY = (y * cellSize - 1.0f) + camera.y;
        bool major = (y % GRID_MAJOR_STEP == 0);
        auto& target = major ? majorLines : minorLines;
        push(target, -1.0f, ndcY, 1.0f, ndcY);
    }

    // Zoom-based fade
    auto fade = [](float v, float a, float b) {
        float t = (v - a) / (b - a);
        if (t < 0.0f) return 0.0f;
        if (t > 1.0f) return 1.0f;
        return t;
        };

    float minorAlpha = fade(cellSize, 0.004f, 0.015f);
    float majorAlpha = fade(cellSize, 0.002f, 0.010f);

    GLuint vao, vbo;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);

    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(0);

    // ---- Minor grid ----
    if (minorAlpha > 0.01f && !minorLines.empty()) {
        glUniform3f(glGetUniformLocation(program, "gridColor"), 0.25f, 0.25f, 0.25f);
        glUniform1f(glGetUniformLocation(program, "gridAlpha"), minorAlpha);
        glBufferData(GL_ARRAY_BUFFER, minorLines.size() * sizeof(float), minorLines.data(), GL_DYNAMIC_DRAW);
        glDrawArrays(GL_LINES, 0, minorLines.size() / 2);
    }

    // ---- Major grid ----
    if (majorAlpha > 0.01f && !majorLines.empty()) {
        glUniform3f(glGetUniformLocation(program, "gridColor"), 0.45f, 0.45f, 0.45f);
        glUniform1f(glGetUniformLocation(program, "gridAlpha"), majorAlpha);
        glBufferData(GL_ARRAY_BUFFER, majorLines.size() * sizeof(float), majorLines.data(), GL_DYNAMIC_DRAW);
        glDrawArrays(GL_LINES, 0, majorLines.size() / 2);
    }

    glDeleteBuffers(1, &vbo);
    glDeleteVertexArrays(1, &vao);
}


// ==================== MAIN ====================

int main() {
    glfwInit();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWmonitor* primary = glfwGetPrimaryMonitor();
    const GLFWvidmode* mode = glfwGetVideoMode(primary);
    GLFWwindow* window = glfwCreateWindow(mode->width, mode->height, "Game of Life", primary, nullptr);
    glfwMakeContextCurrent(window);
    gladLoadGL();

    glfwSetCursorPosCallback(window, cursorPosCallback);
    glfwSetMouseButtonCallback(window, mouseButtonCallback);
    glfwSetScrollCallback(window, scrollCallback);
    glfwSetKeyCallback(window, keyCallback);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    GLuint vs = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vs, 1, &vertexShaderSource, NULL);
    glCompileShader(vs);

    GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fs, 1, &fragmentShaderSource, NULL);
    glCompileShader(fs);

    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);

    float quad[] = { 0,0, 1,0, 1,1, 1,1, 0,1, 0,0 };
    GLuint VAO, VBO, instanceVBO;
    glGenVertexArrays(1, &VAO);
    glGenBuffers(1, &VBO);
    glGenBuffers(1, &instanceVBO);

    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), 0);
    glEnableVertexAttribArray(0);

    glBindBuffer(GL_ARRAY_BUFFER, instanceVBO);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), 0);
    glEnableVertexAttribArray(1);
    glVertexAttribDivisor(1, 1);

    glfwRestoreWindow(window);
    glfwFocusWindow(window);

    resetWorld();

    double lastStep = 0.0;
    float aspect = float(mode->width) / mode->height;

    while (!glfwWindowShouldClose(window)) {
        if (!editMode && glfwGetTime() - lastStep > STEP_DELAY) {
            updateGame();
            lastStep = glfwGetTime();
        }

        std::vector<float> offsets;
        for (auto& kv : world) {
            ChunkCoord c = kv.first;
            Chunk* ch = kv.second;
            for (int y = 0; y < CHUNK_SIZE; y++)
                for (int x = 0; x < CHUNK_SIZE; x++)
                    if (ch->cells[y][x]) {
                        offsets.push_back(((c.x * CHUNK_SIZE + x) * CELL_SIZE - 1) / aspect);
                        offsets.push_back((c.y * CHUNK_SIZE + y) * CELL_SIZE - 1);
                    }
        }

        glBindBuffer(GL_ARRAY_BUFFER, instanceVBO);
        glBufferData(GL_ARRAY_BUFFER, offsets.size() * sizeof(float), offsets.data(), GL_DYNAMIC_DRAW);

        glClearColor(0.05f, 0.05f, 0.1f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        glUseProgram(program);
        glUniform1f(glGetUniformLocation(program, "cellSize"), CELL_SIZE);
        glUniform2f(glGetUniformLocation(program, "cameraOffset"), camera.x, camera.y);
        glUniform1f(glGetUniformLocation(program, "aspect"), aspect);

        glBindVertexArray(VAO);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 6, offsets.size() / 2);

        if (editMode) {
            static GLuint gridProgram = 0;
            if (gridProgram == 0) {
                GLuint vsGrid = glCreateShader(GL_VERTEX_SHADER);
                glShaderSource(vsGrid, 1, &gridVertexShader, NULL);
                glCompileShader(vsGrid);
                GLuint fsGrid = glCreateShader(GL_FRAGMENT_SHADER);
                glShaderSource(fsGrid, 1, &gridFragmentShader, NULL);
                glCompileShader(fsGrid);
                gridProgram = glCreateProgram();
                glAttachShader(gridProgram, vsGrid);
                glAttachShader(gridProgram, fsGrid);
                glLinkProgram(gridProgram);
                glDeleteShader(vsGrid);
                glDeleteShader(fsGrid);
            }
            glUseProgram(gridProgram);
            drawGrid(CELL_SIZE, aspect, gridProgram);
        }

        glfwSwapBuffers(window);
        glfwPollEvents();
    }

    glfwTerminate();
    return 0;
}
