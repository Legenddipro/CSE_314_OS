#include <chrono>
#include <fstream>
#include <iostream>
#include <pthread.h>
#include <random>
#include <unistd.h>
#include <vector>
#include<semaphore.h>
#include <cstdint>   // intptr_t
using namespace std;
#define NO_STATIONS 4  // Maximum time an operative can spend in phase 1
#define SLEEP_MULTIPLIER 1000
int done = 0 ;
int no_groups,phase_2_time;
auto start_time = chrono::high_resolution_clock::now();
long long get_time() {
  auto end_time = chrono::high_resolution_clock::now();
  auto duration = chrono::duration_cast<std::chrono::milliseconds>(
      end_time - start_time);
  long long elapsed_time_ms = duration.count();
  return elapsed_time_ms;
}
// Function to generate a Poisson-distributed random number
int get_random_number() {
  std::random_device rd;
  std::mt19937 generator(rd());

  // Lambda value for the Poisson distribution
  // double lambda = 10000.234;
  double lambda = 5.0; // Adjusted for practical purposes
  std::poisson_distribution<int> poissonDist(lambda);
  return poissonDist(generator);
}

class Operative{
    public:
    int id;
    int group_id;
    int arrival_time;
    int phase1_time;
    int phase2_time;
    int station_id;
    int isLeader;
    pthread_mutex_t print_mutex;
    Operative(int phase1_time,int phase2_time )
        {
            this->phase1_time = phase1_time;
            this->phase2_time = phase2_time;
            this->isLeader = 0;
            pthread_mutex_init(&print_mutex,nullptr);
        }
};
class Group{
    public:
    int id;
    int no_operatives;
    int leader_id;
    int completion_count;
    pthread_mutex_t mutex;     // protects completion_count
    pthread_cond_t  cond;   
    vector<Operative> operatives;
    Group(int id, int no_operatives) {
        this->id = id;
        this->no_operatives = no_operatives;
        this->completion_count = 0;
        pthread_mutex_init(&mutex,nullptr);
        pthread_cond_init(&cond,nullptr);
        // operatives.resize(no_operatives);
    }
    void increase_count()
    {
        pthread_mutex_lock(&mutex);
        completion_count++;
        if(completion_count == no_operatives)
        {
             // Wake up leader if it’s waiting
            pthread_cond_broadcast(&cond);
           
           
        }
        pthread_mutex_unlock(&mutex);
    }
};
class Station {
    public:
    int id;
    pthread_mutex_t mutex;
    pthread_cond_t  cond; // to wake up waiting operatives
    bool            occupied;
};
vector<Station> stations(NO_STATIONS);
vector<Operative> operatives;
vector<Group> groups;
void initialize(int N, int M, int x, int y) {
    int group_id = 1;
    groups.push_back(Group(group_id, M));
    for(int i = 1; i <= N; i++)
    {
         
        Operative op(x,y);
        op.id = i;
        op.group_id = group_id;
        op.station_id =  (i% NO_STATIONS) + 1; // Assigning station_id based on the operative's index
        operatives.push_back(op);
        groups[group_id - 1].operatives.push_back(op);
        if(i % M == 0) {
            groups[group_id - 1].leader_id = i;
            operatives[i-1].isLeader = 1;
            groups[group_id - 1].operatives[M-1].isLeader = 1;
            if (i < N) {
                group_id++;
                groups.push_back(Group(group_id, M));
            }
        }
    }
}
void init_stations()
{
    for(int i = 0; i< NO_STATIONS; i++)
    {
        Station station;
        station.id = i + 1; // Station IDs start from 1
        station.occupied = false;
        pthread_mutex_init(&station.mutex, nullptr);
        pthread_cond_init(&station.cond, nullptr);
        stations[i] = station;
    }
}
void arrive_at_station(int op_id){
    int station_id = (op_id % NO_STATIONS) + 1; 
    Station &st = stations[station_id - 1]; 
    pthread_mutex_lock(&st.mutex);
    while(st.occupied) {
        pthread_cond_wait(&st.cond, &st.mutex); // Wait if the station is occupied
    }
    // Releases st.mutex

// Puts the thread to sleep (no CPU usage) until someone calls pthread_cond_signal or broadcast

// Re-acquires st.mutex before returning
    st.occupied = true;
    pthread_mutex_unlock(&st.mutex);
}

void leave_station(int op_id) {
    int station_id = (op_id % NO_STATIONS) + 1; 
    Station &st = stations[station_id - 1]; 
    pthread_mutex_lock(&st.mutex);
    st.occupied = false; 
    pthread_cond_broadcast(&st.cond); 
    pthread_mutex_unlock(&st.mutex);
}
void blockLeader(Operative * op)
{
    Group &group = groups[op->group_id - 1];
    pthread_mutex_lock(&group.mutex);
    while(group.completion_count < group.no_operatives)
    {
        pthread_cond_wait(&group.cond,&group.mutex);
    }
    long long t = get_time();
      cout << "Unit " << group.id
           << " has completed document recreation phase at time "
           << t << "\n";

      cout << "Leader Operative " << op->id
           << " proceeding to logbook at time " << t << "\n";
    pthread_mutex_unlock(&group.mutex);
}
void writer(int id);
// 4) The operative’s thread function for Phase 1 at the station
void * operative_thread(void *arg) {
    Operative *op = (Operative *)arg;
    // RANDOM delay .................................
    usleep(((get_random_number() % NO_STATIONS) + 1)*SLEEP_MULTIPLIER);
    pthread_mutex_lock(&op->print_mutex);
    cout << "Operative " << op->id << " has arrived at typewriting station at time " << to_string(get_time()) + "\n";
    pthread_mutex_unlock(&op->print_mutex);
    arrive_at_station(op->id);
    usleep(op->phase1_time*SLEEP_MULTIPLIER);
    pthread_mutex_lock(&op->print_mutex);
    cout << "Operative " << op->id << " has completed document recreation at time " << to_string(get_time()) + "\n";
    pthread_mutex_unlock(&op->print_mutex);
    groups[op->group_id - 1].increase_count();
    Group &group = groups[op->group_id - 1];
    leave_station(op->id);
    if(op->isLeader == 1 )
    {
        blockLeader(op);
        writer(op->group_id);
    }
    
    return nullptr;
}
//  A **mutex** `rc_mutex` for accessing to no_readers
pthread_mutex_t rc_mutex;
int no_readers = 0;
sem_t block_writer; 
sem_t rc_access;
int op_completed = 0;
void * reader(void * arg)
{
    int  id = (int)(intptr_t) arg;
    while(true)
    {
        usleep(((get_random_number() % NO_STATIONS) + 1) * SLEEP_MULTIPLIER);
        sem_wait(&rc_access);
        pthread_mutex_lock(&rc_mutex);
        no_readers++;
        if(no_readers == 1)
           sem_wait(&block_writer);
        pthread_mutex_unlock(&rc_mutex);
        sem_post(&rc_access);
        cout << "Intelligence Staff " << id << " began reviewing logbook at time " << to_string(get_time() )<< " Operations completed = "  << op_completed <<"\n";
        sem_wait(&rc_access);
        pthread_mutex_lock(&rc_mutex);
        no_readers--;
        if(no_readers == 0)
            sem_post(&block_writer);
        pthread_mutex_unlock(&rc_mutex);
        sem_post(&rc_access);
        if(done == 1)
            break;
    }
    return nullptr;
}
void writer(int id)
{
    // while(true)
    {
        sem_wait(&block_writer);
        usleep(phase_2_time * SLEEP_MULTIPLIER);
        cout << "Unit " << id << " has completed intelligence distribution at time " << to_string(get_time()) << "\n";
        op_completed++;
        
        if(op_completed == no_groups)
            {
                done = 1;
                // sem_post(&block_writer);
                // break;
            }
        sem_post(&block_writer);
    }
}
void init_readers()
{
    sem_init(&block_writer,0,1);
    pthread_mutex_init(&rc_mutex,nullptr);
    sem_init(&rc_access,0,1);
    
}
int main(int argc, char *argv[]) {
    if (argc != 3) {
    cout << "Usage: ./a.out <input_file> <output_file>" << endl;
    return 0;
  }
  // File handling for input and output redirection
  ifstream inputFile(argv[1]);
  streambuf *cinBuffer = cin.rdbuf(); // Save original cin buffer
  cin.rdbuf(inputFile.rdbuf()); // Redirect cin to input file

  ofstream outputFile(argv[2]);
  streambuf *coutBuffer = cout.rdbuf(); // Save original cout buffer
  cout.rdbuf(outputFile.rdbuf()); // Redirect cout to output file
  int N,M,x,y;
  cin >> N >> M;
  cin>> x >> y;
  no_groups = N / M;
  phase_2_time = y;
  initialize(N, M, x, y);
  init_stations();
  vector<pthread_t> threads;
  threads.resize(operatives.size());
   vector<pthread_t> readers(2);
  init_readers();
  
  for (int i = 0; i< operatives.size(); i++)
  {
    pthread_create(&threads[i],nullptr,operative_thread,&operatives[i]);
    
    
  }
  for(int i = 0; i< readers.size(); i++)
    {
        pthread_create(&readers[i],nullptr,reader,(void *)(intptr_t)(i+1));
    }
  
  for (auto &t :  threads)
    pthread_join(t,nullptr); 
  for(auto &t : readers)
    pthread_join(t,nullptr); 
  cin.rdbuf(cinBuffer);
  cout.rdbuf(coutBuffer);

  return 0;
}