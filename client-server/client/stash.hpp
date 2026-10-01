#include <iostream>
#include <algorithm>
#include <random>
#include <fstream>
#include <cstddef>
#include <cstdio>
#include <utility>

#pragma once

class Stash {

    private:

        std::vector<std::pair<size_t, std::string>> stash; //block id and content
        size_t capacity;


    public:

        Stash(){
            stash.clear();
            capacity = 0;
        }


        void store_stash(std::string & stash_file){


            std::ofstream outputFile(stash_file);
            if (!outputFile.is_open()) {
                std::cerr<<"ERROR: Unable to open the file to store the stash"<<std::endl;
                exit(0); 
            }


            if(stash.size()!=0){
                outputFile << stash[0].first <<","<<stash[0].second;
                for(size_t i=1; i<stash.size(); i++){
                    outputFile <<"\n"<< stash[i].first <<","<<stash[i].second;
                }
            }

            outputFile.close();

        }



        void load_stash(std::string filename, size_t B){
            std::ifstream inputFile(filename); 

            if (!inputFile.is_open()) {
                std::cerr << "Error: Unable to open file with stash" << std::endl;
                exit(0); 
            }

            stash.clear();
            stash.shrink_to_fit();

            std::string line;

            while (std::getline(inputFile, line)) {
                std::string id = line.substr(0, line.find(","));
                std::string content = line.substr(line.find(",")+1);

                size_t id_numerical;
                sscanf(id.c_str(), "%zu", &id_numerical);

                if(content.size() == B+1){ //lst char is an additional \n
                    content.pop_back();
                }

                std::pair<size_t, std::string> element(id_numerical, content); 
                stash.push_back(element);
            }

            inputFile.close();

        }


        //we assume capacity 0 is quel to unbounded stash
        void set_stash_capacity(size_t capacity){
            this->capacity = capacity;
        }



        void add_element(size_t block_id, std::string block_content){

            if(capacity > 0 && capacity == stash.size()){
                std::cerr<<"STASH OVERFLOW: stash is full, impossible add the element"<<std::endl;
                exit(EXIT_FAILURE);
            }

            std::pair<size_t, std::string> element(block_id, block_content); 
            stash.push_back(element);

        }
    


        void get_block_content(size_t block_id, std::string & block_content){

            size_t i;
            bool found = false;
            for(i=0; i<stash.size(); i++){

                found = stash[i].first == block_id;

                if(found){
                    block_content = stash[i].second;
                    break;
                }
            }

            //TO REMOVE IF WE WANT TO SEARCH IN THE STASH BEFORE LOOKING AT THE SERVER
            if(!found){
                std::cerr<<"ERROR: ELEMENT NOT FOUND IN THE STASH"<<std::endl;
                print_stash_state();
                exit(EXIT_FAILURE);
            }
        }

        void update_block_content(size_t block_id, std::string & block_content){

            size_t i;
            bool found = false;
            for(i=0; i<stash.size(); i++){

                found = stash[i].first == block_id;

                if(found){
                    stash[i].second = block_content;
                    break;
                }
            }

            //TO REMOVE IF WE WANT TO SEARCH IN THE STASH BEFORE LOOKING AT THE SERVER
            if(!found){
                std::cerr<<"ERROR: ELEMENT NOT FOUND IN THE STASH"<<std::endl;
                print_stash_state();
                exit(EXIT_FAILURE);
            }

        }


        //MUST BE CANCELLED FROM THE LAST TO THE FIRST BECAUSE THE SIZE AND SO THE INDEXES CHANGE AFTER EACH REMOVAL
        void remove_elements(std::vector<size_t>& indexes){

            for(int i=indexes.size()-1; i>=0; i--) {
                stash.erase(stash.begin() + indexes[i]);
            }

        }




        void print_stash_state(){

            std::cout<<"*********** STASH STATE ***********"<<std::endl;

            for(size_t i=0; i<stash.size(); i++){
                std::cout<<stash[i].first<<", "<<stash[i].second<<std::endl;
            }
            std::cout<<std::endl;
        }


        size_t get_stash_size(){
            return stash.size();
        }


        void get_stash_element(size_t index, size_t & id, std::string & content){
            id = stash[index].first;
            content = stash[index].second;
        }


};