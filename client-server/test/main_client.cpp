#include "../client/client.hpp"

int main(int argc, char* argv[]) {



    if(argc !=6){
        std::cout<<"main N B Z seed_bits stash_capacity"<<std::endl;
        return 0;
    }



    size_t N = atoi(argv[1]);
    size_t B = atoi(argv[2]); //in bytes
    size_t Z = atoi(argv[3]);
    size_t seed_bits = atoi(argv[4]);
    size_t stash_capacity = atoi(argv[5]);


    //INITIALIZATION PARAMETERS
    std::string ring_oram_filename = "text.txt"; //name of the file where the server will store the ring oram tree
    std::string blocks_file = "text_blocks.txt"; // name of the file from which the client will read the blocks
    std::string position_map_file = "text_ps.txt"; //name of the file that will store the position map associated to the ring oram tree
    std::string stash_file = "text_stash.txt"; //name of the file that will contain the stash
    std::string counting_queries_files = "text_num_queries.txt"; //store the number of queries performed to keep track of when a path reshuffle must be performed
    std::string encryption_file = "text_crypto.txt"; //store the number of queries performed to keep track of when a path reshuffle must be performed


    std::string IP = "127.0.0.1";
    std::string block_content;


    //***************************** TEST 1 ************************/

    Client client_1(B, N, Z, seed_bits);
    client_1.change_stash_capacity(stash_capacity);
    client_1.get_client_state();

    client_1.connect_to_server(5000, IP); //after the connection a tree must be created, or loaded
    client_1.create_and_fill_tree("text.txt", "text_blocks.txt", "text_ps.txt", "text_stash.txt");
    client_1.close_connection(position_map_file, stash_file, counting_queries_files, encryption_file);


    client_1.connect_to_server(5000, IP); //after the connection a tree must be created, or loaded
    client_1.select_tree(ring_oram_filename, position_map_file, stash_file, counting_queries_files, encryption_file);

    for(int j=0; j<5; j++){
        for(int i=0; i<N; i++){
            client_1.query(i, block_content, false);
        }
    }

    for(int j=0; j<5; j++){
        for(int i=0; i<N; i++){
            client_1.query(i, block_content, true);
        }
    }


    client_1.close_connection(position_map_file, stash_file, counting_queries_files, encryption_file);


    
    //***************************** TEST 2 ************************/

    Client client_2(B, N, Z, seed_bits);
    client_2.change_stash_capacity(stash_capacity);
    client_2.get_client_state();
    client_2.connect_to_server(5000, IP); 
    client_2.select_tree(ring_oram_filename, position_map_file, stash_file, counting_queries_files, encryption_file);
    
    for(int j=0; j<5; j++){
        for(int i=N-1; i>=0; i--){
            client_2.query(i, block_content, true);
        }
    }

    client_2.close_connection(position_map_file, stash_file, counting_queries_files, encryption_file);








    return 0;

}