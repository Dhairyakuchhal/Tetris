#include <iostream>
#include <cstdint>
#include <cstdlib>
#include <thread>
#include <chrono>
#include <termios.h>
#include <unistd.h>
#include <fcntl.h>
#include <vector>
#include <algorithm>
#include <random>
#include <queue>
#include <climits>

using namespace std;

// --- Input Helper (Preserved for potential manual override) ---
class InputHelper {
    struct termios oldt, newt;
public:
    InputHelper() {
        tcgetattr(STDIN_FILENO, &oldt);
        newt = oldt;
        newt.c_lflag &= ~(ICANON | ECHO);
        tcsetattr(STDIN_FILENO, TCSANOW, &newt);
        fcntl(STDIN_FILENO, F_SETFL, O_NONBLOCK);
    }
    ~InputHelper() {
        tcsetattr(STDIN_FILENO, TCSANOW, &oldt);
    }
    char getKey() {
        char c;
        if (read(STDIN_FILENO, &c, 1) > 0) return c;
        return 0;
    }
};

// --- Constants & Globals ---
const int BOARD_HEIGHT = 22;
const int BOARD_WIDTH = 10;
uint16_t board[BOARD_HEIGHT] = {0};

// Tetromino Definitions (4 rotations per piece)
const uint16_t TETROMINOS[7][4][4] = {
    // I-Piece (Cyan)
    {{0x0000, 0x000F, 0x0000, 0x0000}, {0x0002, 0x0002, 0x0002, 0x0002}, {0x0000, 0x0000, 0x000F, 0x0000}, {0x0004, 0x0004, 0x0004, 0x0004}},
    // J-Piece (Blue)
    {{0x0004, 0x0007, 0x0000, 0x0000}, {0x0003, 0x0002, 0x0002, 0x0000}, {0x0007, 0x0001, 0x0000, 0x0000}, {0x0002, 0x0002, 0x0006, 0x0000}},
    // L-Piece (Orange)
    {{0x0001, 0x0007, 0x0000, 0x0000}, {0x0002, 0x0002, 0x0003, 0x0000}, {0x0007, 0x0004, 0x0000, 0x0000}, {0x0006, 0x0002, 0x0002, 0x0000}},
    // O-Piece (Yellow)
    {{0x0006, 0x0006, 0x0000, 0x0000}, {0x0006, 0x0006, 0x0000, 0x0000}, {0x0006, 0x0006, 0x0000, 0x0000}, {0x0006, 0x0006, 0x0000, 0x0000}},
    // S-Piece (Green)
    {{0x0003, 0x0006, 0x0000, 0x0000}, {0x0002, 0x0003, 0x0001, 0x0000}, {0x0000, 0x0003, 0x0006, 0x0000}, {0x0004, 0x0006, 0x0002, 0x0000}},
    // T-Piece (Purple)
    {{0x0002, 0x0007, 0x0000, 0x0000}, {0x0002, 0x0003, 0x0002, 0x0000}, {0x0007, 0x0002, 0x0000, 0x0000}, {0x0002, 0x0006, 0x0002, 0x0000}},
    // Z-Piece (Red)
    {{0x0006, 0x0003, 0x0000, 0x0000}, {0x0001, 0x0003, 0x0002, 0x0000}, {0x0000, 0x0006, 0x0003, 0x0000}, {0x0002, 0x0006, 0x0004, 0x0000}}
};

// --- Helper Functions ---

const uint16_t* GetPiece(int type, int rotation) {
    return TETROMINOS[type][rotation % 4];
}

void PrintBoard(const uint16_t* piece, int px, int py, int score) {
    // ANSI escape code to clear screen and move cursor to top-left
    // Much smoother than system("clear")
    cout << "\033[2J\033[H"; 
    
    cout << "------- AI TETRIS -------\n";
    // Iterate up to BOARD_HEIGHT - 1 to hide the sentinel floor
    for (int y = 0; y < BOARD_HEIGHT - 1; y++) {
        uint16_t row_to_draw = board[y];
        
        // Overlay current piece
        if (piece && y >= py && y < py + 4) {
            uint16_t piece_row_bits = piece[y - py];
            if (px >= 0) {
                row_to_draw |= (piece_row_bits << px);
            } else {
                row_to_draw |= (piece_row_bits >> (-px));
            }
        }
        
        cout << "|";
        for (int x = 0; x < BOARD_WIDTH; x++) {
            if (row_to_draw & (1 << x)) {
                cout << "[]";
            } else {
                cout << " .";
            }
        }
        cout << "|" << endl;
    }
    cout << "-------------------------\n";
    cout << "Score: " << score << endl;
}

bool CheckCollision(const uint16_t* board_ref, const uint16_t* piece, int px, int py) {
    for (int r = 0; r < 4; r++) {
        uint16_t row_bits = piece[r];
        if (row_bits == 0) continue;
        for (int c = 0; c < 4; c++) {
            if (row_bits & (1 << c)) {
                int board_x = px + c;
                int board_y = py + r;
                
                // Boundaries
                if (board_x < 0 || board_x >= BOARD_WIDTH) return true;
                if (board_y >= BOARD_HEIGHT) return true;
                
                // Board blocks
                if (board_y >= 0) {
                    if (board_ref[board_y] & (1 << board_x)) return true;
                }
            }
        }
    }
    return false;
}

void LockPiece(uint16_t* board_ref, const uint16_t* piece, int px, int py) {
    for (int r = 0; r < 4; r++) {
        uint16_t row_bits = piece[r];
        if (row_bits == 0) continue;
        uint16_t shifted_row = 0;
        if (px >= 0) shifted_row = row_bits << px;
        else shifted_row = row_bits >> (-px);
        
        if (py + r < BOARD_HEIGHT) {
            board_ref[py + r] |= shifted_row;
        }
    }
}

int ClearLines(uint16_t* board_ref) {
    int lines_cleared = 0;
    // Stop at BOARD_HEIGHT - 2 so we don't clear the sentinel floor at index 21
    for (int y = BOARD_HEIGHT - 2; y >= 0; y--) {
        if (board_ref[y] == 0x3FF) { // 0x3FF is 1111111111 (10 bits)
            lines_cleared++;
            for (int k = y; k > 0; k--) {
                board_ref[k] = board_ref[k - 1];
            }
            board_ref[0] = 0;
            y++; // Check the same row again since we shifted down
        }
    }
    return lines_cleared;
}

// --- Randomizer ---
class PieceRandomizer {
private:
    queue<int> piece_order;
    int next_piece;
    int the_piece_after_next;
    vector<int> pieces = {0, 1, 2, 3, 4, 5, 6};
    mt19937 rng; // Mersenne Twister

public:
    PieceRandomizer() {
        rng.seed(random_device()());
        shuffle(pieces.begin(), pieces.end(), rng);
        for (int p : pieces) piece_order.push(p);
        
        next_piece = piece_order.front();
        piece_order.pop();
        the_piece_after_next = piece_order.front();
    }

    int GetNextPiece() {
        if (piece_order.size() == 1) {
            shuffle(pieces.begin(), pieces.end(), rng);
            for (int p : pieces) piece_order.push(p);
        }
        next_piece = the_piece_after_next;
        piece_order.pop();
        the_piece_after_next = piece_order.front();
        return next_piece;
    }
};

// --- AI Logic ---

struct BoardStats {
    int aggregate_height = 0;
    int bumpiness = 0;
    int holes = 0;
    int lines_cleared = 0;
};

BoardStats GetBoardStats(const vector<uint16_t>& temp_board) {
    BoardStats stats = {0, 0, 0, 0};
    int heights[BOARD_WIDTH] = {0};
    
    // NOTE: Loop only to BOARD_HEIGHT - 1 to ignore the sentinel floor
    for (int y = 0; y < BOARD_HEIGHT - 1; y++) {
        if (temp_board[y] == 0x3FF) {
            stats.lines_cleared++;
        }
        if (temp_board[y] != 0) {
            for (int x = 0; x < BOARD_WIDTH; x++) {
                if ((temp_board[y] & (1 << x)) && heights[x] == 0) {
                    heights[x] = (BOARD_HEIGHT - 1) - y;
                }
            }
        }
    }
    
    for (int x = 0; x < BOARD_WIDTH; x++) {
        stats.aggregate_height += heights[x];
        if (x > 0) {
            stats.bumpiness += abs(heights[x] - heights[x - 1]);
        }
        
        int top_block_y = (BOARD_HEIGHT - 1) - heights[x];
        // Count holes below the top block
        for (int y = top_block_y + 1; y < BOARD_HEIGHT - 1; y++) {
            if ((temp_board[y] & (1 << x)) == 0) {
                stats.holes += 1;
            }
        }
    }
    return stats;
}

// Helper to simulate a drop on a copy of the board
vector<uint16_t> GetResultingBoard(const uint16_t* current_board, const uint16_t* piece, int x) {
    vector<uint16_t> copy_board(current_board, current_board + BOARD_HEIGHT);
    int y = 0;
    while (!CheckCollision(copy_board.data(), piece, x, y + 1)) {
        y++;
    }
    LockPiece(copy_board.data(), piece, x, y);
    ClearLines(copy_board.data());
    return copy_board;
}

vector<int> PickBestMove(const uint16_t* current_board, int type) {
    int best_score = INT_MIN;
    int x_out = 0; // Initialize to 0 to prevent UB
    int rot_out = 0;
    
    // Try all rotations and all X positions
    for (int r = 0; r < 4; r++) {
        const uint16_t* current_piece = GetPiece(type, r);
        
        // Define rough bounds for x to optimize loop
        for (int x = -2; x < BOARD_WIDTH; x++) {
            // 1. Can the piece exist here at the top?
            if (CheckCollision(current_board, current_piece, x, 0)) continue;
            
            // 2. Simulate the drop
            vector<uint16_t> resulting_board = GetResultingBoard(current_board, current_piece, x);
            
            // 3. Evaluate
            BoardStats stats = GetBoardStats(resulting_board);
            
            // Dellacherie's Algorithm Weights
            int score = (-0.641836 * stats.aggregate_height) 
                      + (-3.37584 * stats.bumpiness) // Fixed typo in original weight (usually lower than bumpiness)
                      + (-14.1285 * stats.holes) 
                      + (3.79104 * stats.lines_cleared);
                      
            if (score > best_score) {
                best_score = score;
                x_out = x;
                rot_out = r;
            }
        }
    }
    return {x_out, rot_out};
}

// --- Main Loop ---

int main() {
    // Set Sentinel Floor at index 21 (all 1s)
    // This prevents pieces from falling infinitely
    board[21] = 0x3FF; 
    
    PieceRandomizer piece_randomizer;
    int type = piece_randomizer.GetNextPiece();
    int score = 0;
    
    // For rendering timing
    int frame_delay_ms = 50; 

    while (true) {
        // 1. AI Thinks
        // We pass the current board state and piece type
        vector<int> move = PickBestMove(board, type);
        int target_x = move[0];
        int target_rot = move[1];
        
        // Update piece pointer to the chosen rotation
        const uint16_t* current_piece = GetPiece(type, target_rot);
        
        // 2. Calculate Drop Position (Instant Drop Logic)
        int py = 0;
        while (!CheckCollision(board, current_piece, target_x, py + 1)) {
            py++;
        }
        
        // 3. Render the result BEFORE locking
        // This allows the user to see where the piece lands
        PrintBoard(current_piece, target_x, py, score);
        
        // 4. Lock Piece
        LockPiece(board, current_piece, target_x, py);
        
        // 5. Clear Lines
        int lines = ClearLines(board);
        score += lines;
        
        // 6. Spawn Next Piece
        type = piece_randomizer.GetNextPiece();
        
        // Check for Game Over immediately after spawn
        if (CheckCollision(board, GetPiece(type, 0), 3, 0)) {
            cout << "\nGAME OVER - Final Score: " << score << endl;
            break;
        }
        
        // Sleep to visualize the gameplay
        this_thread::sleep_for(chrono::milliseconds(frame_delay_ms));
    }

    return 0;
}