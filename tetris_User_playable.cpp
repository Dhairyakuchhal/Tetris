#include <iostream>
#include <cstdint>
#include <cstdlib>
#include <thread> // For sleep (visualizing the fall)
#include <chrono>
#include <termios.h>
#include <unistd.h>
#include <fcntl.h>
#include <vector>
#include <algorithm>
#include <random>
#include <queue>

using namespace std;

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


const int BOARD_HEIGHT = 22;
const int BOARD_WIDTH = 10;

uint16_t board[BOARD_HEIGHT] = {0};

const uint16_t TETROMINOS[7][4][4] = {
    // -----------------------------------------
    // 0. I-Piece (Cyan) - The "Line"
    // -----------------------------------------
    {
        {0x0000, 0x000F, 0x0000, 0x0000}, // 0: Flat
        {0x0002, 0x0002, 0x0002, 0x0002}, // 1: Vertical
        {0x0000, 0x0000, 0x000F, 0x0000}, // 2: Flat (Lower)
        {0x0004, 0x0004, 0x0004, 0x0004}  // 3: Vertical (Shifted)
    },
    // -----------------------------------------
    // 1. J-Piece (Blue)
    // -----------------------------------------
    {
        {0x0004, 0x0007, 0x0000, 0x0000}, // 0: J Pointing Left (Up)
        {0x0003, 0x0002, 0x0002, 0x0000}, // 1: J Pointing Up (Right)
        {0x0007, 0x0001, 0x0000, 0x0000}, // 2: J Pointing Right (Down)
        {0x0002, 0x0002, 0x0006, 0x0000}  // 3: J Pointing Down (Left)
    },
    // -----------------------------------------
    // 2. L-Piece (Orange)
    // -----------------------------------------
    {
        {0x0001, 0x0007, 0x0000, 0x0000}, // 0: L Pointing Right (Up)
        {0x0002, 0x0002, 0x0003, 0x0000}, // 1: L Pointing Down (Right)
        {0x0007, 0x0004, 0x0000, 0x0000}, // 2: L Pointing Left (Down)
        {0x0006, 0x0002, 0x0002, 0x0000}  // 3: L Pointing Up (Left)
    },
    // -----------------------------------------
    // 3. O-Piece (Yellow) - The Square
    // -----------------------------------------
    {
        {0x0006, 0x0006, 0x0000, 0x0000}, // 0
        {0x0006, 0x0006, 0x0000, 0x0000}, // 1 (No change)
        {0x0006, 0x0006, 0x0000, 0x0000}, // 2 (No change)
        {0x0006, 0x0006, 0x0000, 0x0000}  // 3 (No change)
    },
    // -----------------------------------------
    // 4. S-Piece (Green)
    // -----------------------------------------
    {
        {0x0003, 0x0006, 0x0000, 0x0000}, // 0: Horizontal
        {0x0002, 0x0003, 0x0001, 0x0000}, // 1: Vertical
        {0x0000, 0x0003, 0x0006, 0x0000}, // 2: Horizontal (Shifted)
        {0x0004, 0x0006, 0x0002, 0x0000}  // 3: Vertical (Shifted)
    },
    // -----------------------------------------
    // 5. T-Piece (Purple)
    // -----------------------------------------
    {
        {0x0002, 0x0007, 0x0000, 0x0000}, // 0: Pointing Up
        {0x0002, 0x0003, 0x0002, 0x0000}, // 1: Pointing Right
        {0x0007, 0x0002, 0x0000, 0x0000}, // 2: Pointing Down
        {0x0002, 0x0006, 0x0002, 0x0000}  // 3: Pointing Left
    },
    // -----------------------------------------
    // 6. Z-Piece (Red)
    // -----------------------------------------
    {
        {0x0006, 0x0003, 0x0000, 0x0000}, // 0: Horizontal
        {0x0001, 0x0003, 0x0002, 0x0000}, // 1: Vertical
        {0x0000, 0x0006, 0x0003, 0x0000}, // 2: Horizontal (Shifted)
        {0x0002, 0x0006, 0x0004, 0x0000}  // 3: Vertical (Shifted)
    }
};

const uint16_t* GetPiece(int type, int rotation) {
    return TETROMINOS[type][rotation % 4];
}

void PrintBoard(const uint16_t* piece, int px, int py, int score){
    #ifdef _WIN32
        system("cls");
    #else
        system("clear");
    #endif
    cout << "------- BOARD -------\n";
    for(int y = 0; y  < BOARD_HEIGHT; y++){
        uint16_t row_to_draw = board[y];
        if (piece && y >= py && y < py + 4) {
            uint16_t piece_row_bits = piece[y - py];
            if (px >= 0) {
                row_to_draw |= (piece_row_bits << px);
            } else {
                row_to_draw |= (piece_row_bits >> (-px));
            }
        }
        cout << "|";
        for(int x = 0; x < BOARD_WIDTH;x++){
            if(row_to_draw & (1 << x)){
                cout<<"[]";
            }
            else{
                cout<<" .";
            }
        }
        cout<<"|"<<endl;
    }
    cout<<"---------------------\n";
    cout<<"Score: "<<score<<endl;
}

bool CheckCollision(const uint16_t* piece, int px, int py){
    for (int r = 0; r < 4; r++){
        uint16_t row_bits = piece[r];
        if (row_bits == 0) continue;
        for(int c = 0; c < 4; c++){
            if(row_bits & (1<<c)){
                int board_x = px + c;
                int board_y = py + r;
                if (board_x < 0 || board_x >= BOARD_WIDTH) {
                    return true;
                }
                if (board_y >= BOARD_HEIGHT) {
                    return true;
                }
                if (board_y >= 0) {
                    if (board[board_y] & (1 << board_x)) {
                        return true;
                    }
                }
            }
        }
    }
    return false;
}
void LockPiece(const uint16_t* piece, int px, int py) {
    for (int r = 0; r < 4; r++) {
        uint16_t row_bits = piece[r];
        if (row_bits == 0) continue;
        uint16_t shifted_row = 0;
        if (px >= 0) {
            shifted_row = row_bits << px;
        } else {
            shifted_row = row_bits >> (-px);
        }
        
        board[py + r] |= shifted_row;
    }
}
int ClearLines() {
    int lines_cleared = 0;
    for (int y = 20; y >= 0; y--) {
        if (board[y] == 0x3FF) {
            lines_cleared++;
            for (int k = y; k > 0; k--) {
                board[k] = board[k-1];
            }
            board[0] = 0; 
            y++; 
        }
    }
    return lines_cleared;
}

class PieceRandomizer{
    private:
    queue<int> piece_order;
    int next_piece;
    int the_piece_after_next;
    int pieces[7] = {0,1,2,3,4,5,6};
    public:
    PieceRandomizer(){
        random_shuffle(begin(pieces), end(pieces));
        for(int p: pieces){
            piece_order.push(p);
        }
        next_piece = piece_order.front();
        piece_order.pop();
        the_piece_after_next = piece_order.front();
    }
    int GetNextPiece(){
        if(piece_order.size() == 1){
            random_shuffle(begin(pieces), end(pieces));
            for(int p: pieces){
                piece_order.push(p);
            }
        }
        next_piece = the_piece_after_next;
        piece_order.pop();
        the_piece_after_next = piece_order.front();
        return next_piece;
    }
    int GetThePieceAfterNext(){
        return the_piece_after_next;
    }
};

int main() {
    InputHelper input; 
    
    board[21] = 0x3FF; 

    int type = 5; 
    int rot = 0;
    int px = 3; 
    int py = 0;
    PieceRandomizer piece_randomizer;
    int score = 0;
    
    auto UpdatePiecePointer = [&](int t, int r) {
        return GetPiece(t, r);
    };
    const uint16_t* current_piece = UpdatePiecePointer(type, rot);

    auto last_fall_time = chrono::steady_clock::now();
    int fall_speed_ms = 500; 

    while (true) {
        PrintBoard(current_piece, px, py, score);

        char key = input.getKey();
        
        if (key == 'a') { // MOVE LEFT
            if (!CheckCollision(current_piece, px - 1, py)) 
                px--;
        }
        else if (key == 'd') { // MOVE RIGHT
            if (!CheckCollision(current_piece, px + 1, py)) 
                px++;
        }
        else if (key == 's') { // SOFT DROP (Faster)
            if (!CheckCollision(current_piece, px, py + 1)) 
                py++;
        }
        else if (key == 'w') { // ROTATE
            int next_rot = (rot + 1) % 4;
            const uint16_t* next_shape = UpdatePiecePointer(type, next_rot);
            
            if (!CheckCollision(next_shape, px, py)) {
                rot = next_rot;
                current_piece = next_shape;
            }
        }
        else if (key == 'q') { // QUIT
            break;
        }

        auto now = chrono::steady_clock::now();
        if (chrono::duration_cast<chrono::milliseconds>(now - last_fall_time).count() > fall_speed_ms) {
            if (CheckCollision(current_piece, px, py + 1)) {
                LockPiece(current_piece, px, py);
                int lines = ClearLines(); 
                score += lines;
                px = 3; py = 0; rot = 0;
                type = piece_randomizer.GetNextPiece();
                current_piece = UpdatePiecePointer(type, rot);
                
                if (CheckCollision(current_piece, px, py)) {
                    cout << "GAME OVER\n";
                    break;
                }
            } else {
                py++;
            }
            
            last_fall_time = now;
        }
        this_thread::sleep_for(chrono::milliseconds(30));
    }

    return 0;
}

