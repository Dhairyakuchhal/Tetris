#include <iostream>
#include <cstdint>
#include <cstdlib>
#include <vector>
#include <algorithm>
#include <random>
#include <queue>
#include <climits>
#include <cstring> 
#include <future> 

using namespace std;

const int BOARD_HEIGHT = 22;
const int BOARD_WIDTH = 10;
const int MAX_PIECES = INT_MAX; // Cap games to keep generations fast

const uint16_t TETROMINOS[7][4][4] = {
    {{0x0000, 0x000F, 0x0000, 0x0000}, {0x0002, 0x0002, 0x0002, 0x0002}, {0x0000, 0x0000, 0x000F, 0x0000}, {0x0004, 0x0004, 0x0004, 0x0004}}, // I
    {{0x0004, 0x0007, 0x0000, 0x0000}, {0x0003, 0x0002, 0x0002, 0x0000}, {0x0007, 0x0001, 0x0000, 0x0000}, {0x0002, 0x0002, 0x0006, 0x0000}}, // J
    {{0x0001, 0x0007, 0x0000, 0x0000}, {0x0002, 0x0002, 0x0003, 0x0000}, {0x0007, 0x0004, 0x0000, 0x0000}, {0x0006, 0x0002, 0x0002, 0x0000}}, // L
    {{0x0006, 0x0006, 0x0000, 0x0000}, {0x0006, 0x0006, 0x0000, 0x0000}, {0x0006, 0x0006, 0x0000, 0x0000}, {0x0006, 0x0006, 0x0000, 0x0000}}, // O
    {{0x0003, 0x0006, 0x0000, 0x0000}, {0x0002, 0x0003, 0x0001, 0x0000}, {0x0000, 0x0003, 0x0006, 0x0000}, {0x0004, 0x0006, 0x0002, 0x0000}}, // S
    {{0x0002, 0x0007, 0x0000, 0x0000}, {0x0002, 0x0003, 0x0002, 0x0000}, {0x0007, 0x0002, 0x0000, 0x0000}, {0x0002, 0x0006, 0x0002, 0x0000}}, // T
    {{0x0006, 0x0003, 0x0000, 0x0000}, {0x0001, 0x0003, 0x0002, 0x0000}, {0x0000, 0x0006, 0x0003, 0x0000}, {0x0002, 0x0006, 0x0004, 0x0000}}  // Z
};

const uint16_t* GetPiece(int type, int rotation) {
    return TETROMINOS[type][rotation % 4];
}

// --- THREAD SAFE RNG ---
// This replaces PieceRandomizer to stop the crashes
struct ThreadRNG {
    mt19937 rng;
    vector<int> bag;
    int bag_index;

    ThreadRNG() {
        // Seed based on memory address + time to ensure unique threads
        uint64_t seed = reinterpret_cast<uint64_t>(this) + time(0);
        rng.seed(seed);
        fill_bag();
    }

    void fill_bag() {
        bag = {0, 1, 2, 3, 4, 5, 6};
        shuffle(bag.begin(), bag.end(), rng);
        bag_index = 0;
    }

    int next() {
        if (bag_index >= 7) fill_bag();
        return bag[bag_index++];
    }
};

// --- PHYSICS ENGINE ---

inline bool CheckCollision(const uint16_t* board_ref, const uint16_t* piece, int px, int py){
    for (int r = 0; r < 4; r++){
        uint16_t row_bits = piece[r];
        if (row_bits == 0) continue;
        for(int c = 0; c < 4; c++){
            if(row_bits & (1<<c)){
                int board_x = px + c;
                int board_y = py + r;
                if (board_x < 0 || board_x >= BOARD_WIDTH) return true;
                if (board_y >= BOARD_HEIGHT) return true;
                if (board_y >= 0 && (board_ref[board_y] & (1 << board_x))) return true;
            }
        }
    }
    return false;
}

inline void LockPiece(uint16_t* board_ref, const uint16_t* piece, int px, int py) {
    for (int r = 0; r < 4; r++) {
        uint16_t row_bits = piece[r];
        if (row_bits == 0) continue;
        
        // CRITICAL FIX: Bounds check to prevent Stack Corruption
        if (py + r >= BOARD_HEIGHT) continue; 

        uint16_t shifted_row = (px >= 0) ? (row_bits << px) : (row_bits >> (-px));
        board_ref[py + r] |= shifted_row;
    }
}

inline int ClearLines(uint16_t* board_ref) {
    int lines_cleared = 0;
    for (int y = 20; y >= 0; y--) {
        if (board_ref[y] == 0x3FF) {
            lines_cleared++;
            for (int k = y; k > 0; k--) board_ref[k] = board_ref[k-1];
            board_ref[0] = 0; 
            y++; 
        }
    }
    return lines_cleared;
}

struct BoardStats {
    int aggregate_height = 0;
    int bumpiness = 0;
    int holes = 0;
    int lines_cleared = 0;
};

BoardStats GetBoardStats(const uint16_t* board){
    BoardStats stats = {0,0,0,0};
    int heights[BOARD_WIDTH] = {0};
    uint16_t covered_cols = 0;

    for(int y = 0; y < BOARD_HEIGHT; y++){
        uint16_t row = board[y];
        if (row == 0x3FF) stats.lines_cleared++;
        
        if (covered_cols != 0) {
            uint16_t holes = (~row) & covered_cols;
            stats.holes += __builtin_popcount(holes);
        }
        covered_cols |= row;
    }

    for(int x = 0; x < BOARD_WIDTH; x++){
        for(int y = 0; y < BOARD_HEIGHT; y++){
            if(board[y] & (1<<x)){
                heights[x] = BOARD_HEIGHT - y;
                break;
            }
        }
        stats.aggregate_height += heights[x];
        if(x > 0) stats.bumpiness += abs(heights[x] - heights[x-1]);
    }
    return stats;
}

struct Genome {
    int id; 
    double weight_height;    
    double weight_bumpiness; 
    double weight_holes;     
    double weight_lines;     
    int fitness; 
    int pieces;
};

inline void ComputeResultingBoard(const uint16_t* source, uint16_t* dest, const uint16_t* piece, int x) {
    memcpy(dest, source, BOARD_HEIGHT * sizeof(uint16_t));
    int y = 0;
    while (!CheckCollision(dest, piece, x, y + 1)) y++;
    LockPiece(dest, piece, x, y);
    ClearLines(dest);
}

vector<int> PickBestMove(const uint16_t* current_board, int type, const Genome& g) {
    double best_score = -1e9; 
    int x_out = 3; 
    int rot = 0;
    
    uint16_t temp_board[BOARD_HEIGHT];

    for (int r = 0; r < 4; r++) {
        const uint16_t *current_piece = GetPiece(type, r);
        for (int x = -2; x < BOARD_WIDTH; x++) {
            if (CheckCollision(current_board, current_piece, x, 0)) continue;
            
            ComputeResultingBoard(current_board, temp_board, current_piece, x);
            BoardStats stats = GetBoardStats(temp_board);
            
            double score = (g.weight_height * stats.aggregate_height) + 
                           (g.weight_bumpiness * stats.bumpiness) + 
                           (g.weight_holes * stats.holes) + 
                           (g.weight_lines * stats.lines_cleared);
            
            if (score > best_score) {
                best_score = score;
                x_out = x;
                rot = r;
            }
        }
    }
    return {x_out, rot};
}

vector<int> PlayGame(Genome g) {
    ThreadRNG rng; // Fast, crash-free RNG
    uint16_t local_board[BOARD_HEIGHT] = {0};
    local_board[21] = 0x3FF; 

    int type = rng.next();
    int score = 0;
    int pieces_spawned = 0;

    auto UpdatePiecePointer = [&](int t, int r) { return GetPiece(t, r); };

    // Cap game length to avoid infinite games during training
    while (pieces_spawned < MAX_PIECES) {
        vector<int> move = PickBestMove(local_board, type, g);
        int target_px = move[0];
        int target_rot = move[1];
        
        const uint16_t* current_piece = UpdatePiecePointer(type, target_rot);
        if (CheckCollision(local_board, current_piece, target_px, 0)) break; 
        
        int py = 0;
        while (!CheckCollision(local_board, current_piece, target_px, py + 1)) py++;
        
        LockPiece(local_board, current_piece, target_px, py);
        int lines = ClearLines(local_board); 
        score += lines;
        type = rng.next();
        
        pieces_spawned++;
    }
    return {score, pieces_spawned};
}

double random_double(double min, double max) {
    static mt19937 mt{random_device{}()};
    uniform_real_distribution<double> dist(min, max);
    return dist(mt);
}

int main() {
    srand(time(0));
    int Population_size = 50; 
    int Generations = 20;
    vector<Genome> Population(Population_size);

    for(int i = 0; i < Population_size; i++){
        Population[i].id = i;
        Population[i].weight_height = random_double(-10.0, 0.0);
        Population[i].weight_bumpiness = random_double(-5.0, 0.0);
        Population[i].weight_holes = random_double(-30.0, -1.0); 
        Population[i].weight_lines = random_double(0.0, 10.0);
    }

    for(int gen = 0; gen < Generations; gen++){
        cout << "Simulating Generation: " << gen << flush;
        
        vector<future<void>> futures;
        for (int i = 0; i < Population_size; i++) {
            futures.push_back(async(launch::async, [&Population, i]() {
                vector<int> result = PlayGame(Population[i]);
                Population[i].fitness = result[0];
                Population[i].pieces = result[1];
            }));
        }
        
        for(auto &f : futures) f.get();
        cout << " [DONE]" << endl;

        sort(Population.begin(), Population.end(), [](const Genome& a, const Genome& b) {
            return a.fitness > b.fitness;
        });

        cout << "  Best Bot: " << Population[0].fitness << " Lines (" << Population[0].pieces << " pieces)" << endl;
        cout << "  Weights: H=" << Population[0].weight_height 
             << " B=" << Population[0].weight_bumpiness 
             << " Ho=" << Population[0].weight_holes 
             << " L=" << Population[0].weight_lines << endl;

        vector<Genome> next_gen;
        int elite_count = Population_size * 0.2;
        for (int i = 0; i < elite_count; i++) next_gen.push_back(Population[i]);
        
        while(next_gen.size() < Population_size){
            int p1_idx = rand() % (Population_size / 2);
            int p2_idx = rand() % (Population_size / 2);
            Genome child;
            child.weight_height = (Population[p1_idx].weight_height + Population[p2_idx].weight_height) / 2.0;
            child.weight_bumpiness = (Population[p1_idx].weight_bumpiness + Population[p2_idx].weight_bumpiness) / 2.0;
            child.weight_holes = (Population[p1_idx].weight_holes + Population[p2_idx].weight_holes) / 2.0;
            child.weight_lines = (Population[p1_idx].weight_lines + Population[p2_idx].weight_lines) / 2.0;

            if (random_double(0, 1) < 0.15) child.weight_holes += random_double(-2.0, 2.0);
            if (random_double(0, 1) < 0.15) child.weight_bumpiness += random_double(-1.0, 1.0);
            next_gen.push_back(child);
        }
        Population = next_gen;
    }
    return 0;
}