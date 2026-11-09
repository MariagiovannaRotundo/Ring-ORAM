#include <iostream>
#include <algorithm>
#include <random>
#include <fstream>
#include <cstddef>
#include <cstdio>
#include <utility>
#include <boost/math/distributions/poisson.hpp>
#include <sdsl/bit_vectors.hpp>
#include <sdsl/vectors.hpp>



#include "stash.hpp"
#include "file_manager.hpp"
#include "network-interface.hpp"
#include "encryption.hpp"



class Client {

    private:
        
        //block size in BYTES
        size_t B;
        //number of blocks
        size_t N;
        //real blocks per bucket
        size_t Z;
        //dummy blocks per bucket
        size_t S;
        //frequency of path reshuffle
        size_t A;
        //heigth of the tree (composed of L+1 levels)
        size_t L;
        //log_2 n
        size_t log_n;
        //seed bits
        size_t seed_bits;

        //metadata size per bucket IN BYTES
        size_t metadata_size; 
        //bucket size IN BYTES
        size_t bucket_size;
        //tree size in BYTES
        size_t tree_size;
        //number of leaves
        size_t number_leaves;

        size_t metadata_unencrypt_size; 

        //number of bytes the countain the counter of the accesses to the bucket (we include here the padding bits needed to have metadata blocks size multiple of 8 bits)
        size_t counter_size_bytes;
        //bits inside the bytes with the counter that are used insted for validity bits
        size_t counter_bits_to_discard;

        size_t num_queries;

        //used to keep the information of a query with update started but not finished yet
        bool block_update = false;
        size_t block_update_leaf; //must be called here because the access change the position map mapping
        size_t block_update_id;
        std::vector<size_t> block_update_counters;
        std::vector<std::vector<size_t>>  block_update_block_ids;
        std::vector<sdsl::bit_vector> block_update_checking_bits;


        std::mt19937 g;
        std::string dummy_content;
        std::vector<size_t> random_permutation;

        //position map
        sdsl::int_vector<> position_map;
        

        // //server instance with the data
        Stash stash;
        Network_interface network;
        
        Encryption crypto;

        //***************CLIENT SETTING *******************/


        void compute_S_and_A(size_t Z, size_t * A, size_t * S){

            std::vector<int> valid_A;

            for(float A_tmp = 1; A_tmp<2*Z; A_tmp++){
                if ((float) Z * std::log(2*Z/A_tmp) + A_tmp/2-Z - std::log(4) > 0){
                    valid_A.push_back(A_tmp);
                }
            }

            if(valid_A.size() == 0){
                std::cerr<<"ERROR: no valid A exists given Z="<<Z<<std::endl;
                exit(EXIT_FAILURE);
            }

            *A = *(std::max_element(valid_A.begin(), valid_A.end()));

            double min_value = 1000001;
            double min_S = 1000001;

            for(size_t S_tmp=*A; S_tmp<1000000; S_tmp++){

                boost::math::poisson dist(S_tmp);
                auto x = (2 * Z + S_tmp) * (1 +  boost::math::cdf(dist,*A));

                if(x < min_value){
                    min_value = x;
                    min_S = S_tmp;
                }
            }

            if(min_S == 1000001){
                std::cerr<<"ERROR: no valid S exists given Z="<<Z<<std::endl;
                exit(EXIT_FAILURE);
            }

            *S=min_S;
        }
        

        size_t compute_L(size_t n, size_t A){

            return std::ceil(std::log2((double)(n<<1)/A)); //2n/A
        }



        //********************** POSITION MAP (CLIENT SETTING) **********************/

        void generate_and_store_position_map(std::string & position_map_file){

            std::ofstream outputFile(position_map_file);
            if (!outputFile.is_open()) {
                std::cerr<<"ERROR: Unable to open the file to store the position map"<<std::endl;
                exit(0); 
            }

            std::uniform_int_distribution<std::mt19937::result_type> distrib(0,(1ULL<<L)-1); // distribution in range [0, 2^L-1]

            position_map[0] = distrib(g);
            outputFile << position_map[0];
            for(size_t i=1; i<N; i++){
                position_map[i] = distrib(g);
                outputFile << "\n"<<position_map[i];
            }

            outputFile.close();
        }
        


        void load_position_map(std::string filename){
            std::ifstream inputFile(filename); 

            if (!inputFile.is_open()) {
                std::cerr << "Error: Unable to open file with position map" << std::endl;
                exit(0); 
            }

            std::string line;
            size_t value;
            size_t i = 0;

            while (std::getline(inputFile, line)) {

                if(i >= N){
                    std::cout<<"ERROR: Position-map file contains more than N entries"<<std::endl;
                    exit(0);
                }

                sscanf(line.c_str(), "%zu", &value);
                position_map[i] = value;
                i++;
            }

            if(i != N){
                std::cout<<"ERROR: loaded position map values are smaller than number of blocks"<<std::endl;
                exit(0);
            }

            inputFile.close();

        }
        

        size_t get_new_mapping(){

            std::uniform_int_distribution<std::mt19937::result_type> distrib(0,(1ULL<<L)-1); // distribution in range [0, 2^L-1]

            return distrib(g);

        }


        void store_updated_position_map(std::string & position_map_file){

            std::ofstream outputFile(position_map_file);
            if (!outputFile.is_open()) {
                std::cerr<<"ERROR: Unable to open the file to store the position map"<<std::endl;
                exit(0); 
            }

            outputFile << position_map[0];
            for(size_t i=1; i<N; i++){
                outputFile << "\n"<<position_map[i];
            }
            outputFile.close();
        }




        //************** METADATA BLOCK *************/


        void create_metadata_block(std::vector<size_t> blocks_ids, std::string & metadata_content){

            size_t bits_counter_and_validity_bits = (counter_size_bytes<<3) - counter_bits_to_discard + Z + S; //*8 = <<3
            size_t bytes_counter_and_validity_bits = std::ceil((double)bits_counter_and_validity_bits/8);

            std::vector<size_t> shuffled_ids;
            for(size_t i = 0; i<random_permutation.size(); i++){
                if(random_permutation[i] < blocks_ids.size()){ //not < Z because real blocks can be less than Z
                    shuffled_ids.push_back(blocks_ids[random_permutation[i]]);
                }
            }
            for(size_t i = blocks_ids.size(); i<Z; i++){
                shuffled_ids.push_back((1ULL<<log_n)-1); //fake (reserved content for dummy ids)
            }


            // WRITING COUNTER AND VALIDITY BITS

            size_t bits_to_fill;
            if(bits_counter_and_validity_bits % 8 == 0){ //if counter and validity bits occupy full bytes 
                for(size_t i=0; i< bytes_counter_and_validity_bits; i++){
                    metadata_content.push_back((unsigned char) 0);
                }
                bits_to_fill = 8;
            }
            else{ //counter and validy bits not occupy full bytes, but he last byte also include bits from blocks id
                for(size_t i=0; i< bytes_counter_and_validity_bits -1; i++){
                    metadata_content.push_back((unsigned char) 0);
                }
                bits_to_fill = 8 - (bits_counter_and_validity_bits % 8);
            }


            //WRITING THE IDS

            unsigned char partial_content = (unsigned char) 0;

            for(size_t i=0; i< shuffled_ids.size(); i++){
                size_t bits_id_to_write = log_n;
                size_t block_id = shuffled_ids[i];

                do{

                    if(bits_id_to_write >= bits_to_fill){
                        partial_content |= (unsigned char) (block_id >> (bits_id_to_write - bits_to_fill));
                        metadata_content.push_back(partial_content);

                        bits_id_to_write -= bits_to_fill;
                        bits_to_fill = 8;
                        partial_content = (unsigned char) 0;
                    }
                    else{
                        partial_content |= (unsigned char) (block_id << (bits_to_fill - bits_id_to_write));

                        bits_to_fill -= bits_id_to_write;

                        bits_id_to_write = 0;
                    }
                }
                while(bits_id_to_write > 0);
            }

                
            //ADD CHECKING BITS

            for(size_t i = 0; i<random_permutation.size(); i++){

                //(random_permutation[i] < Z) == 1 then is real block.  (random_permutation[i] < Z) == 0 is dummy block
                

                partial_content |= (random_permutation[i] < blocks_ids.size())<<(bits_to_fill-1);

                bits_to_fill--;

                if(bits_to_fill == 0){
                    metadata_content.push_back(partial_content);
                    bits_to_fill = 8;
                    partial_content = (unsigned char) 0;
                }
            }


            if(metadata_content.size() + 16 == metadata_size -1){
                metadata_content.push_back(partial_content);
            }

            //random generation of the seed            
            unsigned char seed_bytes[16];
            if (RAND_bytes(seed_bytes, seed_bits>>3) != 1) { //seed_bits>>3 = seed_bits/8
                std::cerr<<"ERROR IN THE SEED GENERATION "<<std::endl;
                exit(EXIT_FAILURE);
            }
            for(size_t i=0; i<16; i++){
                metadata_content.push_back(seed_bytes[i]);
            }

            if(metadata_size != metadata_content.size()){
                std::cerr<<"ERROR in metadata block creation: final size different from expected "<<std::endl;
                exit(EXIT_FAILURE);
            }


        }




        void extrapolate_metadata(std::string metadata_content, size_t & counter, sdsl::bit_vector& validity_bits, std::vector<size_t> & block_ids, sdsl::bit_vector & checking_bits){

            if(metadata_content.size() != metadata_size){
                std::cerr<<"ERROR: wrong content passed for metadata extrapolation"<<std::endl;
            }

            counter = 0;
            block_ids.clear();

            // EXTRAPOLATE COUNTER AND VALIDITY BITS
            
            if(counter_bits_to_discard == 0){
                //counter occupies full bytes
                for(size_t i=0; i<counter_size_bytes; i++){
                    counter <<= 8;
                    counter |= (unsigned char) metadata_content[i];
                }
                for(size_t i=0; i<Z+S; i++){
                    validity_bits[i] = (metadata_content[counter_size_bytes + (i>>3)]>> 7-(i%8)) & 1;
                }
            }
            else{
                for(size_t i=0; i<counter_size_bytes-1; i++){
                    counter <<= 8;
                    counter |= (unsigned char) metadata_content[i];
                }
                counter <<= (8 - counter_bits_to_discard);
                counter |= (unsigned char) (metadata_content[counter_size_bytes-1]>>counter_bits_to_discard);

                for(size_t i=0; i<counter_bits_to_discard && i<Z+S; i++){
                    validity_bits[i] = (metadata_content[counter_size_bytes-1]>> counter_bits_to_discard-i-1) & 1;
                }
                for(int i=0; i<Z+S-counter_bits_to_discard; i++){ //we use and int here because counter_bits_to_discard can be > Z+S
                    validity_bits[i+counter_bits_to_discard] = (metadata_content[counter_size_bytes + (i>>3)]>> 7-(i%8)) & 1;
                }
            }

            
            //EXTRAPOLATING THE IDS
            size_t bits_up_ids = (counter_size_bytes<<3) - counter_bits_to_discard + Z + S; //*8 = <<3

            size_t bits_to_read = 8-(bits_up_ids % 8);
            size_t byte_offset = std::ceil((double)bits_up_ids/8) - (bits_to_read!=8);

            
            for(size_t i=0; i<Z; i++){ //ids are always Z (padded if real blocks are < Z at bucket contruction time)

                size_t id = 0;
                size_t id_bits_to_read = log_n;

                do{
                    if(id_bits_to_read >= bits_to_read){


                        id <<= bits_to_read;
                        id |= (unsigned char) metadata_content[byte_offset] & ((1ULL<<bits_to_read) - 1);

                        byte_offset ++;
                        id_bits_to_read -= bits_to_read;
                        bits_to_read = 8;
                    }
                    else{
                        id <<= id_bits_to_read;
                        id |= (unsigned char) (metadata_content[byte_offset] >> bits_to_read-id_bits_to_read ) & ((1ULL<<id_bits_to_read) - 1);

                        bits_to_read -= id_bits_to_read;
                        id_bits_to_read = 0;
                    }
                }
                while(id_bits_to_read > 0);

                block_ids.push_back(id);

            }


            //EXTRAPOLATE CHECKING BITS
            size_t bits_up_checking_bits = (counter_size_bytes<<3) - counter_bits_to_discard + Z + S +  Z * log_n; //*8 = <<3
            bits_to_read = 8-(bits_up_checking_bits % 8);
            byte_offset = std::ceil((double)bits_up_checking_bits/8) - (bits_to_read!=8);


            if(bits_to_read == 8){ //we start a new bytes
                for(size_t i=0; i<Z+S; i++){
                    checking_bits[i] = (metadata_content[byte_offset + (i>>3)]>> 7-(i%8)) & 1;
                }
            }
            else{//bits_to_read in [1,7]
                for(size_t i=0; i<bits_to_read && i<Z+S; i++){
                    checking_bits[i] = (metadata_content[byte_offset]>> bits_to_read-i-1) & 1;
                }
                for(int i=0; i<Z+S-bits_to_read; i++){ //we use and int here because bits_to_read can be > Z+S
                    checking_bits[i+bits_to_read] = (metadata_content[byte_offset +1 + (i>>3)]>> 7-(i%8)) & 1;
                }
            }
        }


        // FOR DEBUG
        void print_metadata(size_t & counter, sdsl::bit_vector& validity_bits, std::vector<size_t> & block_ids, sdsl::bit_vector & checking_bits){

            std::cout<<"counter "<<counter<<std::endl;
            std::cout<<"validity bits: ";
            for(size_t i=0; i<validity_bits.size(); i++){
                std::cout<<validity_bits[i]<<" ";
            }
            std::cout<<"\nblocks id: ";
            for(size_t i=0; i<block_ids.size(); i++){
                std::cout<<block_ids[i]<<" ";
            }
            std::cout<<"\nchecking bits: ";
            for(size_t i=0; i<checking_bits.size(); i++){
                std::cout<<checking_bits[i]<<" ";
            }
            std::cout<<"\n\n";

        }


        void encrypt_metadata_block(std::string & plain_metadata, std::string & encrypted_metadata, uint64_t bucket_id){

            encrypted_metadata = plain_metadata.substr(0, metadata_unencrypt_size);

            std::string metadata_to_encrypt = plain_metadata.substr(metadata_unencrypt_size);

            if(metadata_to_encrypt.size() + metadata_unencrypt_size != metadata_size){
                std::cerr<<"ERORR IN THE METADATA SIZE TO ENCRYPT "<<std::endl;
                exit(EXIT_FAILURE);
            }

            std::string metadata_encrypted;
            crypto.encrypt_data(metadata_to_encrypt, metadata_encrypted, bucket_id, metadata_to_encrypt.size());

            encrypted_metadata.append(metadata_encrypted);

        }


        void decrypt_metadata_block(std::string & encrypted_metadata, std::string & plain_metadata, uint64_t bucket_id){

            plain_metadata = encrypted_metadata.substr(0, metadata_unencrypt_size);

            std::string metadata_to_decrypt = encrypted_metadata.substr(metadata_unencrypt_size);

            if(metadata_to_decrypt.size() + metadata_unencrypt_size != metadata_size){
                std::cerr<<"ERORR IN THE METADATA SIZE TO DECRYPT "<<std::endl;
                exit(EXIT_FAILURE);
            }

            std::string metadata_decrypted;
            crypto.decrypt_data(metadata_to_decrypt, metadata_decrypted, bucket_id, metadata_to_decrypt.size());

            plain_metadata.append(metadata_decrypted);

        }


        //************** BUCKET CREATION/READING *************/



        //given up to Z blocks, creates the buckets
        void create_encrypted_bucket(std::vector<size_t> & blocks_ids, std::vector<std::string> & blocks_content, std::string & bucket_content, uint64_t bucket_id){

            if(blocks_ids.size() != blocks_content.size()){
                std::cerr<<"ERROR in the creation of a bucket: non matching number of blocks id and content "<<std::endl;
                exit(EXIT_FAILURE);
            }

            std::shuffle(random_permutation.begin(), random_permutation.end(), g);

            std::string metadata;
            create_metadata_block(blocks_ids, metadata);

            //ENCRYPT METADATA
            encrypt_metadata_block(metadata, bucket_content, bucket_id*(Z+S+1));

            std::string encrypted_string;
            for(size_t i=0; i<Z+S; i++){
                if(random_permutation[i] < blocks_ids.size()){ //real block
                    crypto.encrypt_data(blocks_content[random_permutation[i]], encrypted_string, bucket_id*(Z+S+1)+i+1, B);
                }
                else{
                    crypto.encrypt_data(dummy_content, encrypted_string, bucket_id*(Z+S+1)+i+1, B); //+1 because position 0 is for metadata
                }
                bucket_content.append(encrypted_string);
            }

            if(bucket_size != bucket_content.size()){
                std::cerr<<"ERROR in bucket block creation: final size different from expected "<<std::endl;
                exit(EXIT_FAILURE);
            }

        }






        //******************** ACCESS UTILS ****************************/

        size_t select_random_dummy(std::vector<size_t>& valid_dummies){

            if(valid_dummies.size() == 0){
                std::cerr<<"ERROR: no valid dummy block has been found"<<std::endl;
                exit(EXIT_FAILURE);
            }

            std::uniform_int_distribution<size_t> dist(0, valid_dummies.size()-1); 
            return valid_dummies[dist(g)];
        }



        void select_blocks_to_retrieve(size_t block_id, std::vector<size_t>& blocks_pos, size_t & level_real_block,
            std::vector<sdsl::bit_vector> & validity_bits, std::vector<std::vector<size_t>> & block_ids, std::vector<sdsl::bit_vector>& checking_bits){

            // size_t access_counter;
            // sdsl::bit_vector validity_bits= sdsl::bit_vector(Z+S, 0);
            // std::vector<size_t> block_ids;
            // sdsl::bit_vector checking_bits = sdsl::bit_vector(Z+S, 0);

            std::vector<size_t> pos_valid_dummy;
            level_real_block = L+2;

            for(size_t i=0; i<L+1; i++){
               
                //FOR DEBUG
                // print_metadata(access_counter, validity_bits, block_ids, checking_bits);

                size_t j = 0;
                size_t num_real_block = 0; //non valid position --> [0, Z+S-1]
                for(j=0; j<block_ids[i].size(); j++){

                    if(block_ids[i][j] == (1ULL<<log_n)-1){//dummy value used for padding of ids
                        break;
                    }
                    if(block_ids[i][j] == block_id){
                        num_real_block = j+1;
                    }
                }

                //identify the block to retrieve and its position
                if(num_real_block != 0){ //the block we are searching for is in the bucket

                    for(j=0; j<Z+S; j++){
                        num_real_block -= checking_bits[i][j];

                        if(num_real_block == 0){
                            break;
                        }

                    }
                    //check if the block is valid or not (read or not previously)
                    if(j<Z+S && validity_bits[i][j] == 0){ //valid
                        blocks_pos.push_back(j);
                        level_real_block = i;
                        continue;
                    }
                }

                //the real block is not in the bucket or  the validity bit is set to 1 (so one dummy block must be selected)
                pos_valid_dummy.clear();
                for(j=0; j<Z+S; j++){
                    if(checking_bits[i][j] == 0 && validity_bits[i][j]==0){ //valid dummy block
                        pos_valid_dummy.push_back(j);
                    }
                }

                size_t pos = select_random_dummy(pos_valid_dummy);
                blocks_pos.push_back(pos);
            }
        }



        void XOR_of_two_strings(std::string & s1, std::string & s2, std::string & s_out){

            if(s1.size() != s2.size()){
                std::cerr<<"ERROR: required XOR between strings with different lengths"<<std::endl;
                exit(EXIT_FAILURE);
            }
            if(s1.size() != s_out.size()){
                s_out.resize(s1.size());
            }
                
            for(size_t i=0; i<s1.size(); i++){
                s_out[i] = (unsigned char) s1[i]^s2[i];
            }

        }

        


        //counters is used to analyze later if there are buckets that must be reshuffle
        void access(size_t block_id, std::string & block_content, bool xor_blocks, std::vector<size_t>& counters, std::vector<std::vector<size_t>> & block_ids, std::vector<sdsl::bit_vector>& checking_bits){

            //read where the block is mapped on
            size_t leaf = position_map[block_id];

            //get metadata of the path from the server 
            std::vector<std::string> encrypted_metadata;
            network.get_path_metadata(leaf, encrypted_metadata, metadata_size, L+1);

            if(encrypted_metadata.size()!=L+1){
                std::cerr<<"ERROR: number of read metadata blocks != L+1"<<std::endl;
                exit(EXIT_FAILURE);
            }


            std::vector<std::string> metadata;
            size_t bucket_id;

            for(uint64_t i=0 ; i<L+1; i++){
                std::string plain_metadata;
                bucket_id = (leaf >> L - i) + (1ULL<<i) -1;

                decrypt_metadata_block(encrypted_metadata[i], plain_metadata, bucket_id*(Z+S+1));
                metadata.push_back(plain_metadata);
            }

            encrypted_metadata.clear();

            std::vector<size_t> blocks_pos;
            std::vector<std::string> blocks_encrypted_content;
            size_t level_real_block;

            std::vector<sdsl::bit_vector> validity_bits;

            for(size_t i=0; i<L+1; i++){
                counters.push_back(0);
                sdsl::bit_vector validity_bits_tmp= sdsl::bit_vector(Z+S, 0);
                validity_bits.push_back(validity_bits_tmp);
                std::vector<size_t> block_ids_tmp;
                block_ids.push_back(block_ids_tmp);
                sdsl::bit_vector checking_bits_tmp = sdsl::bit_vector(Z+S, 0);
                checking_bits.push_back(checking_bits_tmp);

                extrapolate_metadata(metadata[i], counters.back(), validity_bits.back(), block_ids.back(), checking_bits.back());
                // print_metadata(counters[i], validity_bits[i], block_ids[i], checking_bits[i]);
                
            }
            select_blocks_to_retrieve(block_id, blocks_pos, level_real_block, validity_bits, block_ids, checking_bits);

            network.get_path_blocks(leaf, blocks_pos, blocks_encrypted_content, xor_blocks, B);

            if(level_real_block == L+2){//real valid block has not been found ---> all dummy asked and received. discard everything
                //search in the stash
                stash.get_block_content(block_id, block_content);
            }
            else{

                if(xor_blocks){
                    for(size_t i=0; i<L+1; i++){

                        if(i == level_real_block){
                            continue;
                        }

                        bucket_id = (leaf >> L - i) + (1ULL<<i) -1;

                        std::string encrypted_dummy;
                        crypto.re_encrypt_data(dummy_content, encrypted_dummy, bucket_id*(Z+S+1)+blocks_pos[i]+1, B); //+1 to skip metadata block

                        XOR_of_two_strings(blocks_encrypted_content[0], encrypted_dummy, blocks_encrypted_content[0]);
                    }

                    bucket_id = (leaf >> L - level_real_block) + (1ULL<<level_real_block) -1;
                    crypto.decrypt_data(blocks_encrypted_content[0], block_content, bucket_id*(Z+S+1)+blocks_pos[level_real_block]+1, B); //+1 to skip metadata block
                
                }
                else{   
                    bucket_id = (leaf >> L - level_real_block) + (1ULL<<level_real_block) -1;
                    crypto.decrypt_data(blocks_encrypted_content[level_real_block], block_content, bucket_id*(Z+S+1)+blocks_pos[level_real_block]+1, B); //+1 to skip metadata block
                }

                //add the element to the stash
                stash.add_element(block_id, block_content);

                
            }

            //remap the element to another leaf
            position_map[block_id] = get_new_mapping(); 
            

        }

       



        //***************** PATH RESHUFFLE **************/

        //64 bits values are assumed
        size_t reverse_path_bits(size_t path_to_reshuffle){

            path_to_reshuffle = (path_to_reshuffle & 0xFFFFFFFF00000000) >> 32 | (path_to_reshuffle & 0xFFFFFFFF) << 32;
            path_to_reshuffle = (path_to_reshuffle & 0xFFFF0000FFFF0000) >> 16 | (path_to_reshuffle & 0xFFFF0000FFFF) << 16;
            path_to_reshuffle = (path_to_reshuffle & 0xFF00FF00FF00FF00) >> 8 | (path_to_reshuffle & 0xFF00FF00FF00FF) << 8;
            path_to_reshuffle = (path_to_reshuffle & 0xF0F0F0F0F0F0F0F0) >> 4 | (path_to_reshuffle & 0xF0F0F0F0F0F0F0F) << 4;
            path_to_reshuffle = (path_to_reshuffle & 0xCCCCCCCCCCCCCCCC) >> 2 | (path_to_reshuffle & 0x3333333333333333) << 2;
            path_to_reshuffle = (path_to_reshuffle & 0xAAAAAAAAAAAAAAAA) >> 1 | (path_to_reshuffle & 0x5555555555555555) << 1;

            path_to_reshuffle >>= (64-L);

            return path_to_reshuffle;

        }


        void select_blocks_path_reshuffle(std::vector<std::string>& metadata, std::vector<size_t>& blocks_pos, std::vector<bool>& real_blocks, std::vector<size_t>& real_blocks_ids){

            size_t access_counter;
            sdsl::bit_vector validity_bits= sdsl::bit_vector(Z+S, 0);
            std::vector<size_t> block_ids;
            sdsl::bit_vector checking_bits = sdsl::bit_vector(Z+S, 0);

            std::vector<size_t> pos_valid_dummy;
            std::vector<size_t> pos_valid_real;


            for(size_t i=0; i<L+1; i++){
                //extrapolate information from metadata
                extrapolate_metadata(metadata[i], access_counter, validity_bits, block_ids, checking_bits);
                // print_metadata(access_counter, validity_bits, block_ids, checking_bits);

                pos_valid_dummy.clear();
                pos_valid_real.clear();
                size_t seen_real_blocks = 0;

                for(size_t j=0; j<Z+S; j++){

                    if(validity_bits[j] == 0){ //if the block is valid (non read). just ignore the ones invalid

                        if(checking_bits[j] == 0){ //if dummy block
                            pos_valid_dummy.push_back(j);
                        }
                        else{//if real block
                            pos_valid_real.push_back(j);
                            real_blocks_ids.push_back(block_ids[seen_real_blocks]);
                        }
                    }

                    seen_real_blocks += checking_bits[j];
                }

                if(pos_valid_dummy.size() + pos_valid_real.size()< Z){
                    std::cerr<<"ERROR: LESS THAN Z VALID DUMMY/REAL BLOCKS FOUND "<<std::endl;
                    exit(EXIT_FAILURE);
                }

                std::shuffle(pos_valid_dummy.begin(), pos_valid_dummy.end(), g); //to choose random dummy blocks among the valid
                pos_valid_dummy.resize(Z - pos_valid_real.size());  //we chose the dummy blocks to reach Z blocks in total
                if(pos_valid_dummy.size() > 0){
                    std::sort(pos_valid_dummy.begin(), pos_valid_dummy.end());
                }

                size_t j = 0;
                size_t k = 0;
                while(j<pos_valid_dummy.size() && k<pos_valid_real.size()){
                    if(pos_valid_dummy[j] < pos_valid_real[k]){
                        blocks_pos.push_back(pos_valid_dummy[j]);
                        real_blocks.push_back(false);
                        j++;
                    }else{
                        blocks_pos.push_back(pos_valid_real[k]);
                        real_blocks.push_back(true);
                        k++;
                    }
                }
                while(k<pos_valid_real.size()){
                    blocks_pos.push_back(pos_valid_real[k]);
                    real_blocks.push_back(true);
                    k++;
                }
                while(j<pos_valid_dummy.size()){
                    blocks_pos.push_back(pos_valid_dummy[j]);
                    real_blocks.push_back(false);
                    j++;
                }
            }
        }





        void add_real_blocks_to_stash(size_t path_id_reshuffle, std::vector<std::string> & encrypted_blocks_content, std::vector<bool> & real_blocks, std::vector<size_t>& real_blocks_ids, std::vector<size_t> & blocks_pos){

            if(encrypted_blocks_content.size() != real_blocks.size()){
                std::cerr<<"ERROR: mismatch real blocks mapping size and retrieved contents"<<std::endl;
                exit(EXIT_FAILURE);
            }

            size_t seen_real_blocks = 0;

            size_t bucket_id;

            for(uint64_t i=0 ; i<L+1; i++){
                for(uint64_t j = 0; j<Z; j++){

                    if(real_blocks[i*Z+j]==1){//real block

                        std::string plain_content;

                        bucket_id = (path_id_reshuffle >> L - i) + (1ULL<<i) -1;
                        crypto.decrypt_data(encrypted_blocks_content[i*Z+j], plain_content, bucket_id*(Z+S+1)+blocks_pos[i*Z+j]+1, B); //+1 to skip metadata block

                        stash.add_element(real_blocks_ids[seen_real_blocks], plain_content);
                        seen_real_blocks++;
                    }
                }
            }

            encrypted_blocks_content.clear();
            real_blocks.clear();
            real_blocks_ids.clear();

        }





        





        void select_path_blocks(size_t path_id, std::vector<std::vector<size_t>>& ids, std::vector<std::vector<std::string>>& contents){


            std::vector<size_t> indexes_to_remove;

            size_t full_buckets = 0; //keep track of how many buckets are full. if all are full we an stop the stash scan

            //prepare the vectors, one for each bucket
            for(size_t i=0; i<L+1; i++){
                std::vector<size_t> bucket_ids;
                std::vector<std::string> bucket_contents;

                ids.push_back(bucket_ids);
                contents.push_back(bucket_contents);
            }


            for(size_t i = 0; i < stash.get_stash_size() && full_buckets<L+1; i++){

                size_t curr_id;
                std::string curr_content;
                stash.get_stash_element(i, curr_id, curr_content);

                for(size_t j = 0 ; j<L+1; j++){

                    if(ids[L-j].size()<Z && (position_map[curr_id]>>j) == (path_id>>j)){ //if bucket not full yet. if full just go to the next level
                        //valid for the block at level L-j
                        ids[L-j].push_back(curr_id);
                        contents[L-j].push_back(curr_content);

                        indexes_to_remove.push_back(i);

                        full_buckets += (ids[L-j].size()==Z);

                        break; //each element can iserted on only one bucket
                    }
                    
                }

                //everything can go in the root
                // if(ids[0].size() < Z && (indexes_to_remove.size()==0 || indexes_to_remove.back() != i)){//root not full and block not included in any bucket yet
                //     ids[0].push_back(curr_id);
                //     contents[0].push_back(curr_content);
                //     indexes_to_remove.push_back(i);

                //     full_buckets += (ids[0].size()==Z);
                    
                // }
            }   

            //remove the selected blocks from the stash
            stash.remove_elements(indexes_to_remove);

        }







        
        void generate_new_buckets(size_t path_id, std::vector<std::string> & new_contents){

            std::vector<std::vector<size_t>> ids;
            std::vector<std::vector<std::string>> contents;

            // stash.print_stash_state();

            select_path_blocks(path_id, ids, contents);

            // std::cerr<<"selected blocks from the stash"<<std::endl;
            // for(size_t i=0; i<ids.size(); i++){
            //     for(size_t j=0; j<ids[i].size(); j++){
            //         std::cerr<<"level: "<<i<<" "<<ids[i][j]<<", "<<contents[i][j]<<", leaf "<<position_map[ids[i][j]]<<std::endl;
            //     }
            // }

            // //permutation is done by the create_bucket_method
            for(size_t i=0; i<L+1; i++){
                std::string bucket_content;

                size_t bucket_id = (path_id >> L - i) + (1ULL<<i) -1;

                create_encrypted_bucket(ids[i], contents[i], bucket_content, bucket_id);

                new_contents.push_back(bucket_content);
            }

        }







        void path_reshuffle(size_t path_id_reshuffle){

            std::vector<std::string> encrypted_metadata;
            network.get_path_metadata(path_id_reshuffle, encrypted_metadata, metadata_size, L+1);

            if(encrypted_metadata.size()!=L+1){
                std::cerr<<"ERROR: number of read metadata blocks != L+1"<<std::endl;
                exit(EXIT_FAILURE);
            }

            std::vector<std::string> metadata;
            size_t bucket_id;

            for(uint64_t i=0 ; i<L+1; i++){
                std::string plain_metadata;
                bucket_id = (path_id_reshuffle >> L - i) + (1ULL<<i) -1;

                decrypt_metadata_block(encrypted_metadata[i], plain_metadata, bucket_id*(Z+S+1));
                metadata.push_back(plain_metadata);
            }

            encrypted_metadata.clear();

            // std::cerr<<"read metadata "<<std::endl;

            //ANALIZE METADATA AND ASK FOR REAL (AND POSSIBLY DUMMY) VALID BLOCKS
            std::vector<size_t> blocks_pos;
            std::vector<bool> real_blocks;
            std::vector<size_t> real_blocks_ids;
            select_blocks_path_reshuffle(metadata, blocks_pos, real_blocks, real_blocks_ids);

            // std::cerr<<"blocks selected "<<std::endl;

            std::vector<std::string> encrypted_blocks_content;
            network.start_path_reshuffle(path_id_reshuffle, blocks_pos, encrypted_blocks_content, B);

            add_real_blocks_to_stash(path_id_reshuffle, encrypted_blocks_content, real_blocks, real_blocks_ids, blocks_pos);

            blocks_pos.clear();

            // std::cerr<<"added "<<std::endl;

            //GENERATE NEW CONTENT FOR ALL THE BUCKETS ALONG THE PATH
            std::vector<std::string> new_contents;
            //new contents are already encrypted
            generate_new_buckets(path_id_reshuffle, new_contents); //INVOLVE ALSO THE STASH

            // std::cerr<<"new bucket "<<std::endl;

            network.end_path_reshuffle(path_id_reshuffle, new_contents, bucket_size);

            //we reset the number after all paths have been reshuffle to start again from the first path
            if(num_queries/A == (1ULL<<L)){
                num_queries = 0;
            }

            // std::cerr<<"end path reshuffle "<<std::endl;

        }





        //**************************EARLY RESHUFFLE ***********************


        



        //level is L for the leaves and 0 for the root
        void select_bucket_blocks(size_t path_id, size_t level, std::vector<size_t>& bucket_ids, std::vector<std::string>& bucket_contents){

            bucket_ids.clear();
            bucket_contents.clear();

            std::vector<size_t> indexes_to_remove;

            for(size_t i = 0; i < stash.get_stash_size() && bucket_ids.size()<Z; i++){

                size_t curr_id;
                std::string curr_content;
                stash.get_stash_element(i, curr_id, curr_content);

                if((position_map[curr_id]>>L-level) == (path_id>>L-level)){ //if bucket not full yet. if full just go to the next level

                    // std::cout<<"selected element from the stash "<<curr_id<<" position map value "<<position_map[curr_id]<<std::endl;
                    // std::cout<<"position_map[curr_id]>>L-level "<<(position_map[curr_id]>>L-level)<<std::endl;
                    // std::cout<<"path_id>>L-level "<<(path_id>>L-level)<<std::endl;

                    //valid for the block at level L-j
                    bucket_ids.push_back(curr_id);
                    bucket_contents.push_back(curr_content);

                    indexes_to_remove.push_back(i);
                }
                    
            }   

            stash.remove_elements(indexes_to_remove);

        }



        //EARLY RESHUFFLE
        void early_reshuffle(size_t path_id, size_t level, std::vector<size_t> & ids, sdsl::bit_vector & checking_bits){


            std::vector<size_t> blocks_pos; //will contain the positions of the retrieved real or dummy blocks
            std::vector<std::string> blocks_contents; // will contain the content of the blocks

            
            network.start_bucket_early_reshuffle(path_id, level, blocks_pos, blocks_contents, B, Z);

            if(blocks_pos.size() != blocks_contents.size()){
                std::cerr<<"ERROR: block position and concents have different sizes"<<std::endl;
                exit(EXIT_FAILURE);
            }

            size_t seen_real_blocks = 0;
            size_t j = 0;
            for(size_t i=0; i<checking_bits.size() && j<blocks_pos.size(); i++){

                if(i == blocks_pos[j]){ //because block positions are sorted

                    if(checking_bits[blocks_pos[j]] == 1){//real block. add it to the stash

                        uint64_t bucket_id = (path_id >> L - level) + (1ULL<<level) -1;
                        std::string plain_content;
                        
                        crypto.decrypt_data(blocks_contents[j], plain_content, bucket_id*(Z+S+1)+blocks_pos[j]+1, B); //+1 to skip metadata block

                        stash.add_element(ids[seen_real_blocks], plain_content);
                    }

                    ++j;
                }

                seen_real_blocks += checking_bits[i];
            }

            blocks_contents.clear();

            // SELECT BLOCKS FROM STASH
            std::vector<size_t> blocks_ids;

            select_bucket_blocks(path_id, level, blocks_ids, blocks_contents);

            std::string bucket_content;
            size_t bucket_id = (path_id >> L - level) + (1ULL<<level) -1;

            create_encrypted_bucket(blocks_ids, blocks_contents, bucket_content, bucket_id);

            network.end_bucket_early_reshuffle(path_id, level, bucket_content, bucket_size);
        }



        //FOR DEBUG
        // void print_tree_state(){

        //     std::cout<<"***************** TREE STATE *******************"<<std::endl;

        //     for(size_t leaf = 0; leaf<(1ULL<<L); leaf++){

        //         std::cout<<"\nMETADATA PATH "<<leaf<<std::endl;

        //         //get metadata of the path from the server 
        //         std::vector<std::string> metadata;
        //         server.get_path_metadata(leaf, metadata);

        //         if(metadata.size()!=L+1){
        //             std::cerr<<"ERROR: number of read metadata blocks != L+1"<<std::endl;
        //         }

        //         size_t counters;
        //         sdsl::bit_vector validity_bits = sdsl::bit_vector(Z+S, 0);
        //         std::vector<size_t> block_ids;
        //         sdsl::bit_vector checking_bits = sdsl::bit_vector(Z+S, 0);

        //         for(size_t i=0; i<L+1; i++){
        //             extrapolate_metadata(metadata[i], counters, validity_bits, block_ids, checking_bits);
        //             // print_metadata(counters, validity_bits, block_ids, checking_bits);
        //         }
        //     }
        // }

        



        void store_num_performed_queries(std::string & num_queries_file){

            std::ofstream outputFile(num_queries_file);
            if (!outputFile.is_open()) {
                std::cerr<<"ERROR: Unable to open the file to store the position map"<<std::endl;
                exit(0); 
            }

            outputFile << num_queries;
            outputFile.close();
        }


        void load_num_queries(std::string & filename){
            std::ifstream inputFile(filename); 

            if (!inputFile.is_open()) {
                std::cerr << "Error: Unable to open file with position map" << std::endl;
                exit(0); 
            }

            std::string line;

            std::getline(inputFile, line);
            sscanf(line.c_str(), "%zu", &num_queries);
            

            inputFile.close();

        }





    public:

        //element_size is in bytes
        Client(size_t B, size_t number_blocks, size_t Z, size_t seed_bits){

            if(B==0 || Z==0 || number_blocks == 0){
                std::cerr<<"invalid parameters for data storage"<<std::endl;
                exit(EXIT_FAILURE);
            }


            size_t S;
            size_t A;
            compute_S_and_A(Z, &A, &S);

            this->B = B;
            this->N = number_blocks;

            this->Z = Z;
            this->A = A;
            this->S = S;
            this->L = compute_L(N, A);
            this->log_n = std::ceil(std::log2((double)N+1)); //plus 1 because we use an id for dummy blocks (when we need to pad because of Z real blocks per bucket)
            this->seed_bits = seed_bits;

            //number of nodes of the tree
            size_t number_of_nodes = (1ULL<<L+1)-1;  //= pow(2, L+1)-1;

            //metadata size per bucket
            // log S + 2(Z+S) + Z log n + 128 bits
            size_t metadata_first_part_bits = std::ceil(std::log2((double)S)) + Z+S;
            size_t metadata_first_part_bytes = std::ceil((double)metadata_first_part_bits/8);

            //useful for update of counter and validity bits
            size_t counter_size_bits = std::ceil(std::log2((double)S)) + metadata_first_part_bytes*8 - metadata_first_part_bits;
            size_t counter_size_bytes = std::ceil((double)counter_size_bits/8);
            size_t counter_bits_to_discard = counter_size_bytes * 8 - counter_size_bits;
            size_t plus_1_of_counter = 1ULL<<counter_bits_to_discard; //= pow(2,counter_bits_to_discard);

            size_t metadata_second_part_bits = Z+S + Z * log_n + seed_bits;
            size_t metadata_second_part_bytes = std::ceil((double)metadata_second_part_bits/8);

            size_t metadata_size_bytes = metadata_first_part_bytes + metadata_second_part_bytes;

            //total bucket size = metadata + (Z+S)B bits
            size_t bucket_size = metadata_size_bytes + (Z+S)*B;
            //total tree size
            size_t tree_size = bucket_size * number_of_nodes;
            //number of leaves of the tree
            size_t number_leaves = 1ULL<<L; //= pow(2, L);


            this->metadata_size = metadata_size_bytes;
            this->metadata_unencrypt_size = metadata_first_part_bytes;
            this->bucket_size = bucket_size;
            this->tree_size = tree_size;
            this->number_leaves = number_leaves;
            this->counter_size_bytes = counter_size_bytes;
            this->counter_bits_to_discard = counter_bits_to_discard;

            sdsl::int_vector<> position_map_tmp(N);
            for(size_t i=0; i<N; i++){
                position_map_tmp[i] = (1ULL<<(L-1));
            }
            sdsl::util::bit_compress(position_map_tmp); 
            position_map = position_map_tmp;


            std::random_device rd;
            std::mt19937 g(rd());
            this->g = g;

            for(size_t i=0; i<B; i++){
                dummy_content.push_back((unsigned char)0);
            }
            
            for(size_t i=0; i<Z+S; i++){
                random_permutation.push_back(i); //from 0 to Z+S-1 (included)
            }

            this->num_queries = 0;

            crypto.initialize(0, number_of_nodes, Z, S);
        }



        //just for debug
        void get_client_state(){

            std::cout<<"B "<<B<<std::endl;
            std::cout<<"N "<<N<<std::endl;
            std::cout<<"Z "<<Z<<std::endl;
            std::cout<<"S "<<S<<std::endl;
            std::cout<<"A "<<A<<std::endl;
            std::cout<<"L "<<L<<std::endl;
            std::cout<<"log_n "<<log_n<<std::endl;

            std::cout<<"metadata_size "<<metadata_size<<std::endl;
            std::cout<<"bucket_size "<<bucket_size<<std::endl;

            std::cout<<"tree_size "<<tree_size<<std::endl;
            std::cout<<"number_leaves "<<number_leaves<<std::endl;
            std::cout<<"counter_size_bytes "<<counter_size_bytes<<std::endl;
            std::cout<<"counter_bits_to_discard "<<counter_bits_to_discard<<std::endl;

            // std::cout<<"random permutation ";
            // for(size_t i =0; i<random_permutation.size();i++){
            //     std::cout<<random_permutation[i]<<" ";
            // }
            std::cout<<std::endl;
        }



        void connect_to_server(int port, std::string & ip){
            int res = network.connect_to(port, ip);
            if(res < 0){
                std::cout<<"connection to the server failed "<<std::endl;
                exit(0); 
            }
            std::cout<<"successfully connected to the server"<<std::endl;
        }


        void select_tree(std::string& filename_storage, std::string& filename_pos_map, std::string& filename_stash, std::string& num_queries_file, std::string& encryption_file){
            
            network.load_tree(L, B, Z, S, log_n, seed_bits, filename_storage);

            load_position_map(filename_pos_map);
            stash.load_stash(filename_stash, B);
            load_num_queries(num_queries_file);

            crypto.load_state(encryption_file);

            // print_tree_state();
        }



        void close_connection(std::string& filename_pos_map, std::string&  filename_stash, std::string&  num_queries_file, std::string& encryption_file){
            // print_tree_state();
            // stash.print_stash_state();

            store_updated_position_map(filename_pos_map);
            stash.store_stash(filename_stash);
            store_num_performed_queries(num_queries_file);
            crypto.store_state(encryption_file);

            network.close_connection();
        }


        void set_stash_capacity(size_t capacity){
            stash.set_stash_capacity(capacity);
        }

        


        //we assume blocks are ready and stored in a file on the storage. we also assume that the number of blocks is know being equal to the number of row of the file
        void create_and_fill_tree(std::string storage_filename, std::string blocks_filename, std::string position_map_filename, std::string stash_filename){

            std::vector<size_t> stash_block_ids;
            File_manager storage_builder; 

            network.create_tree(L, B, Z, S, log_n, seed_bits, storage_filename, tree_size/bucket_size);

            generate_and_store_position_map(position_map_filename);

            storage_builder.prepare_buckets_content(N, stash_block_ids, Z, L, position_map);
            storage_builder.prepare_block_reading(blocks_filename);

            for(size_t i=0; i<tree_size/bucket_size; i++){ //for each bucket

                size_t counter = 0;
                std::vector<size_t> blocks_ids;
                std::vector<std::string> blocks_content;

                storage_builder.get_bucket_info(i, counter, blocks_ids, blocks_content, B, Z);

                std::string bucket_content;
                //create the bucket to store on the server
                create_encrypted_bucket(blocks_ids, blocks_content, bucket_content, i);

                //ask the server to store the bucket
                network.fill_bucket(bucket_content, bucket_size);
            }

            //fill the stash and store it on a file
            for(size_t i=0; i<stash_block_ids.size() ; i++){
                std::string block_content;
                storage_builder.get_block_content(stash_block_ids[i], B, block_content);
                stash.add_element(stash_block_ids[i], block_content);
            }

            // //save the stash on a file
            stash.store_stash(stash_filename);
            storage_builder.free_file_manager();

        }


        

        void query(size_t block_id, std::string & block_content, bool xor_blocks){

            if(block_update){
                std::cerr<<"error: a query cannot be performed before finishing the previous one "<<std::endl;
                return;
            }

            if(block_id >= N){
                std::cerr<<"invalid block id passed to access operation "<<std::endl;
                return;
            }

            size_t leaf = position_map[block_id]; //must be called here because the access change the position map mapping

            std::vector<size_t> counters;
            std::vector<std::vector<size_t>>  block_ids;
            std::vector<sdsl::bit_vector> checking_bits;
            access(block_id, block_content, xor_blocks, counters, block_ids, checking_bits);
            

            //FOR DEBUG
            // std::cout<<"block id : "<<block_id<<" block_content "<<block_content<<" old mapping "<<leaf<<" new mapping "<<position_map[block_id]<<std::endl;

            //PATH RESHUFFLE
            size_t path_id_reshuffle = (1ULL<<L);

            num_queries++;
            if(num_queries % A == 0){ //we should perform a path reshuffle

                path_id_reshuffle = reverse_path_bits(num_queries/A -1);
                path_reshuffle(path_id_reshuffle);

                // print_tree_state();

                // std::cout<<"reshuffle path "<<path_id_reshuffle<<std::endl;
            }

            // //EARLY RESHUFFLE
            for(size_t i=0; i<counters.size(); i++){

                if(counters[i]==S-1){ //minus oe because we consider the old not updated counters

                    if(path_id_reshuffle < (1ULL<<L)){ //PATH RESHUFFLE HAPPENED

                        size_t bucket_id = (leaf >> L - i) + (1ULL<<i) -1;
                        size_t reshuffled_bucket_id = (path_id_reshuffle >> L - i) + (1ULL<<i) -1;

                        if(reshuffled_bucket_id != bucket_id){ // if the bucket was not reshuffled during a path reshuffle
                
                            // std::cout<<"\nearly reshuffle path "<<leaf<<" level "<<i<<std::endl;

                            early_reshuffle(leaf, i, block_ids[i], checking_bits[i]);
                            // stash.print_stash_state();

                        }
                    }
                    else{
                        //RESHUFFLE
                        // std::cout<<"\nearly reshuffle path "<<leaf<<" level "<<i<<std::endl;

                        early_reshuffle(leaf, i, block_ids[i], checking_bits[i]);
                        // stash.print_stash_state();
                    }

                }
            }
        }


        void start_query_with_update(size_t block_id, std::string & block_content, bool xor_blocks){

          
            if(block_update){
                std::cerr<<"error: a query cannot be performed before finishing the previous one "<<std::endl;
                return;
            }

            if(block_id >= N){
                std::cerr<<"invalid block id passed to access operation "<<std::endl;
                return;
            }

            block_update_id = block_id;

            block_update_leaf = position_map[block_id]; //must be called here because the access change the position map mapping
            access(block_id, block_content, xor_blocks, block_update_counters, block_update_block_ids, block_update_checking_bits);
        

            block_update = true;

            //FOR DEBUG
            // std::cout<<"block id : "<<block_id<<" block_content "<<block_content<<" old mapping "<<leaf<<" new mapping "<<position_map[block_id]<<std::endl;
        
        }



        void end_query_with_update(std::string & new_block_content){

            if(!block_update){
                std::cerr<<"error: first part of the query not performed "<<std::endl;
                return;
            }

            //update block with id block_update_id in the stash
            stash.update_block_content(block_update_id, new_block_content);

            //FOR DEBUG
            // std::cout<<"block id : "<<block_id<<" block_content "<<block_content<<" old mapping "<<leaf<<" new mapping "<<position_map[block_id]<<std::endl;

            //PATH RESHUFFLE
            size_t path_id_reshuffle = (1ULL<<L);

            num_queries++;
            if(num_queries % A == 0){ //we should perform a path reshuffle

                path_id_reshuffle = reverse_path_bits(num_queries/A -1);
                path_reshuffle(path_id_reshuffle);

                // print_tree_state();

                // std::cout<<"reshuffle path "<<path_id_reshuffle<<std::endl;
            }

            // //EARLY RESHUFFLE
            for(size_t i=0; i<block_update_counters.size(); i++){

                if(block_update_counters[i]==S-1){ //minus oe because we consider the old not updated counters
                    // std::cout<<"earlly reshuffle path "<<path_id_reshuffle<<std::endl;
                    if(path_id_reshuffle < (1ULL<<L)){ //PATH RESHUFFLE HAPPENED

                        size_t bucket_id = (block_update_leaf >> L - i) + (1ULL<<i) -1;
                        size_t reshuffled_bucket_id = (path_id_reshuffle >> L - i) + (1ULL<<i) -1;

                        if(reshuffled_bucket_id != bucket_id){ // if the bucket was not reshuffled during a path reshuffle
                            early_reshuffle(block_update_leaf, i, block_update_block_ids[i], block_update_checking_bits[i]);
                        }
                    }
                    else{
                        early_reshuffle(block_update_leaf, i, block_update_block_ids[i], block_update_checking_bits[i]);
                    }

                }
            }
            block_update = false;

            block_update_counters.clear();
            block_update_block_ids.clear();
            block_update_checking_bits.clear();

        }

        


};