#include <Game/Game.hpp>

int main(int argc, char** argv){

    try {
        Game game(LaunchOptions::parse(argc, argv));
        return game.run();
    } 
    catch (const std::exception& e){
        std::cerr << "Fatal Error during startup: " << e.what() << std::endl;
        return EXIT_FAILURE;
    }
    
    return 0;
}