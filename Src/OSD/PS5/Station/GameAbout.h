/*
 * Supermodel PS5 port: a line about each game, for the shelf's Details.
 *
 * Written for this port. A game is matched by the start of its title (the
 * longest match wins), so one line covers its versions and cabinets.
 */
#pragma once

#include <cctype>
#include <cstring>
#include <strings.h>
#include <string>

namespace PS5Station
{
  struct GameAboutEntry
  {
    const char *title;
    const char *about;
  };

  static const GameAboutEntry GAME_ABOUT[] = {
    { "Air Rescue", "A helicopter rescue game: fly through danger zones and winch the survivors to safety." },
    { "Air Walkers", "An arcade action game on Sega's hardware." },
    { "Alien3: The Gun", "A light gun shooter on the film's story: blast your way through waves of aliens in a prison colony." },
    { "Arabian Fight", "A brawler in an Arabian Nights setting, its sprite fighters battling across scaling 3D-looking backdrops." },
    { "Behind Enemy Lines", "An action game set behind the lines of a war." },
    { "Burning Rival", "A one-on-one fighting game with a cast of street brawlers, on Sega's System 32." },
    { "Cyber Troopers Virtual-On Oratorio Tangram", "The sequel to Virtual-On: faster mech duels in 3D arenas, steered with two sticks." },
    { "Cyber Troopers Virtual-On", "Giant robots duel in 3D arenas, each steered and fired with two arcade sticks." },
    { "Dark Edge", "A fighting game that moves its sprite fighters around a 3D-looking arena." },
    { "Daytona USA 2 - Power Edition", "Daytona USA 2 tuned up: a new course, more cars and the Battle on the Edge tracks." },
    { "Daytona USA 2", "The sequel to Daytona USA: stock car racing on new courses, on the Model 3." },
    { "Daytona USA", "Sega's stock car racer: three tracks, a big field of cars and a famous soundtrack." },
    { "Dead or Alive", "Tecmo's fast 3D fighting game, built around counters and a danger zone at the ring's edge." },
    { "Desert Tank", "Command a tank in a desert war, firing on enemy armour and aircraft." },
    { "Dirt Devils", "Off-road rally racing over dirt and gravel courses." },
    { "Dragon Ball Z", "A fighting game with the cast of Dragon Ball Z." },
    { "Dynamite Baseball", "Japanese professional baseball in 3D." },
    { "Dynamite Cop", "A brawler: board a hijacked ship and fight through it with anything you can pick up." },
    { "Dynamite Deka 2", "A brawler: board a hijacked ship and fight through it with anything you can pick up." },
    { "Emergency Call Ambulance", "Drive an ambulance through city traffic to get patients to hospital in time." },
    { "F1 Exhaust Note", "Formula One racing on Sega's System 32." },
    { "F1 Super Lap", "Formula One racing on Sega's System 32, its sequel to F1 Exhaust Note." },
    { "Fighting Vipers 2", "The sequel to Fighting Vipers: armoured fighters in caged arenas, now on the Model 3." },
    { "Fighting Vipers", "A 3D fighting game where the fighters wear armour that breaks, in arenas walled in by fences." },
    { "Get Bass", "Bass fishing: cast, work the lure and reel in a catch with a rod-shaped controller." },
    { "Golden Axe: The Revenge of Death Adder", "The Golden Axe sequel: a fantasy brawler for up to four players." },
    { "Gunblade NY", "A light gun shooter from a helicopter gunship over New York." },
    { "Hanguk Pro Yagu", "Korean professional baseball in 3D." },
    { "Hard Dunk", "Three-on-three street basketball." },
    { "Harley-Davidson and L.A. Riders", "Ride a Harley-Davidson around Los Angeles, from checkpoint to checkpoint." },
    { "Holosseum", "A one-on-one fighting game whose sprite fighters can move around a 3D arena." },
    { "INDY 500", "IndyCar racing round the Indianapolis Motor Speedway and other tracks." },
    { "Jurassic Park", "A light gun ride through Jurassic Park in a jeep, dinosaurs on every side." },
    { "L.A. Machineguns", "A machine gun shooter: fight off an invasion of robots across Los Angeles." },
    { "Last Bronx", "A 3D fighting game with weapons, its fighters gang members in Tokyo." },
    { "Le Mans 24", "Endurance racing round Le Mans, by day and by night." },
    { "Magical Truck Adventure", "A side-on adventure for two, pumping a handcar's lever to race along the tracks." },
    { "Manx TT Superbike", "Motorcycle racing on the Isle of Man's TT course, on a sit-on bike cabinet." },
    { "Motor Raid", "Futuristic motorcycle racing where you fight the other riders as you go." },
    { "NetMerc", "A first-person shooter played with a headset, from Sega's VR attractions." },
    { "OutRunners", "The OutRun sequel: drive across the world with a rival at your side." },
    { "Over Rev", "Arcade racing on mountain and city courses." },
    { "Pilot Kids", "A cute vertical shoot 'em up for one or two players." },
    { "Power Sled", "Snowmobile racing for up to eight linked players." },
    { "Rad Mobile", "Race across the United States, day and night, in all weathers." },
    { "Rad Rally", "Rally racing on Sega's System 32." },
    { "Rail Chase 2", "A rollercoaster ride with a gun, in a mine cart racing through danger." },
    { "Real3D PRO-1000", "Real3D's image generator: the 3D hardware Sega's Model 3 is built on." },
    { "Royal Ascot II", "Horse racing for many players, betting and riding at Royal Ascot." },
    { "Scud Race", "Sega's GT racer: supercars like the McLaren F1 on four courses." },
    { "Sega Bass Fishing", "Bass fishing: cast, work the lure and reel in a catch with a rod-shaped controller." },
    { "Sega Rally 2", "The sequel to Sega Rally: more cars and stages, on the Model 3." },
    { "Sega Rally Championship", "Rally racing on gravel, mud and tarmac, with Toyota Celicas and Lancia Deltas." },
    { "Sega Ski Super G", "Downhill skiing on a cabinet you stand on." },
    { "Sega Touring Car Championship", "Touring car racing with cars from Germany's DTM." },
    { "Sega Water Ski", "Water skiing on a cabinet you stand on." },
    { "SegaSonic the Hedgehog", "Sonic's arcade adventure for three players, played with trackballs." },
    { "Ski Champ", "Skiing slaloms and downhills with a stand-on controller." },
    { "Sky Target", "A jet fighter shooter flown from behind the plane." },
    { "Slip Stream", "A racing game." },
    { "Sonic Championship", "Sonic and friends in a 3D fighting game." },
    { "Sonic the Fighters", "Sonic and friends in a 3D fighting game." },
    { "Spider-Man: The Videogame", "Spider-Man and his friends fight through New York in a side-on brawler." },
    { "Spikeout", "A 3D brawler for up to four players, fighting through a city's gangs." },
    { "Stadium Cross", "Motocross racing in stadiums on a sit-on bike cabinet." },
    { "Star Wars Arcade", "Fly an X-wing or Y-wing into battle against the Empire." },
    { "Star Wars Trilogy Arcade", "Scenes from the first three Star Wars films: fly, ride and duel with a lightsaber." },
    { "Super GT 24h", "Scud Race's Japanese version: GT racing on the same four courses." },
    { "Super Visual Football", "Football with national teams, from Sega's Virtua Striker line." },
    { "Super Visual Soccer", "Football with national teams, from Sega's Virtua Striker line." },
    { "The House of the Dead", "A light gun horror shooter: fight zombies through a mansion to rescue the hostages." },
    { "The J.League", "Japanese league football, from the J.League's teams." },
    { "The Lost World", "A light gun shooter on the Jurassic Park sequel: fight dinosaurs across the island." },
    { "The Ocean Hunter", "A light gun shooter on the high seas, hunting sea monsters." },
    { "Title Fight", "Boxing played with two hand grips you punch with." },
    { "Top Skater", "Skateboarding on a board-shaped controller, doing tricks down the course." },
    { "Virtua Cop 2", "The sequel to Virtua Cop: more polygon police shoot-outs with a light gun." },
    { "Virtua Cop", "A light gun police shooter in 3D, where the enemies react to where you hit them." },
    { "Virtua Fighter 2", "The sequel to Virtua Fighter: new fighters, smoother 3D, on the Model 2." },
    { "Virtua Fighter 3", "The third Virtua Fighter: fighters on uneven ground, with a dodge button." },
    { "Virtua Fighter", "The first 3D fighting game: polygon fighters in a ring." },
    { "Virtua Formula", "Virtua Racing's formula cars on a sit-in cabinet for linked players." },
    { "Virtua Racing", "Formula racing in 3D polygons, with views you can change as you drive." },
    { "Virtua Striker 2", "Football with national teams in 3D, played with a stick and three buttons." },
    { "Virtua Striker", "Football with national teams in 3D, played with a stick and three buttons." },
    { "Wave Runner", "Jet ski racing on a sit-on cabinet." },
    { "Wing War", "Dogfights between planes, flown from the cockpit or behind." },
  };

  // The line about a game, by its title: "" when there is none
  inline const char *GameAbout(const std::string &title)
  {
    const GameAboutEntry *best = nullptr;
    size_t bestLen = 0;
    for (const GameAboutEntry &e : GAME_ABOUT)
    {
      const size_t n = strlen(e.title);
      if (n > bestLen && title.size() >= n && strncasecmp(title.c_str(), e.title, n) == 0 &&
          (title.size() == n || !isalnum((unsigned char)title[n])))
      {
        best = &e;
        bestLen = n;
      }
    }
    return best ? best->about : "";
  }
}
