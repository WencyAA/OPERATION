#include <rclcpp/rclcpp.hpp>
#include <rclcpp_action/rclcpp_action.hpp>
#include <moveit_pick_place/action/prompt.hpp>

#include <ncurses.h>
#include <thread>
#include <chrono>

using Prompt = moveit_pick_place::action::Prompt;
using GoalHandlePrompt = rclcpp_action::ServerGoalHandle<Prompt>;

class PromptActionServer : public rclcpp::Node
{
public:
    PromptActionServer() : Node("prompt_action_server")
    {
        using namespace std::placeholders;

        action_server_ = rclcpp_action::create_server<Prompt>(
            this,
            "prompt",
            std::bind(&PromptActionServer::handle_goal, this, _1, _2),
            std::bind(&PromptActionServer::handle_cancel, this, _1),
            std::bind(&PromptActionServer::handle_accepted, this, _1)
        );

        RCLCPP_INFO(this->get_logger(), "Prompt Action Server ready.");
    }

private:
    rclcpp_action::Server<Prompt>::SharedPtr action_server_;

    rclcpp_action::GoalResponse handle_goal(const rclcpp_action::GoalUUID &, std::shared_ptr<const Prompt::Goal>)
    {
        RCLCPP_INFO(this->get_logger(), "Received a goal.");
        return rclcpp_action::GoalResponse::ACCEPT_AND_EXECUTE;
    }

    rclcpp_action::CancelResponse handle_cancel(const std::shared_ptr<GoalHandlePrompt>)
    {
        return rclcpp_action::CancelResponse::REJECT;
    }

    void handle_accepted(const std::shared_ptr<GoalHandlePrompt> goal_handle)
    {
        std::thread{std::bind(&PromptActionServer::execute, this, goal_handle)}.detach();
    }

    void execute(const std::shared_ptr<GoalHandlePrompt> goal_handle)
    {
        auto goal = goal_handle->get_goal();
        Prompt::Result result;

        // Initialize ncurses
        initscr();
        noecho();
        cbreak();
        keypad(stdscr, TRUE);
        curs_set(0);

        const int y = 5;
        const int x_continue = 10;
        const int x_reset = 30;
        int current = 0; // 0: continue, 1: reset

        while (true && rclcpp::ok())
        {
            clear();
            mvprintw(1, 5, goal->prompt.c_str());
            attron(current == 0 ? A_REVERSE : A_NORMAL);
            mvprintw(y, x_continue, "[ CONTINUE ]");
            attroff(current == 0 ? A_REVERSE : A_NORMAL);
            attron(current == 1 ? A_REVERSE : A_NORMAL);
            mvprintw(y, x_reset, "[ RESET ]");
            attroff(current == 1 ? A_REVERSE : A_NORMAL);
            refresh();

            int ch = getch();
            if (ch == KEY_LEFT || ch == KEY_RIGHT)
            {
                current = 1 - current; // toggle
            }
            else if (ch == '\n')
            {
                break;
            }
        }

        result.proceed = (current == 0);

        endwin();  // Cleanup ncurses

        goal_handle->succeed(std::make_shared<Prompt::Result>(result));
        RCLCPP_INFO(this->get_logger(), "Prompt completed: %s", result.proceed ? "CONTINUE" : "RESET");
    }
};

int main(int argc, char **argv)
{
    rclcpp::init(argc, argv);
    rclcpp::spin(std::make_shared<PromptActionServer>());
    rclcpp::shutdown();
    return 0;
}
