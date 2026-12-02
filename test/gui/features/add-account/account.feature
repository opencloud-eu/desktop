Feature: adding accounts
    As a user
    I want to be able join multiple opencloud servers to the client
    So that I can sync data with various organisations

    Background:
        Given user "Alice" has been created in the server with default attributes


    Scenario: Check default options in advanced configuration
        Given the user has started the client
        And the user has entered the following account information:
            | server | %local_server% |
        When the user adds the following user credentials:
            | user     | Alice |
            | password | 1234  |
        And the user opens the advanced configuration
        Then the synchronize all existing spaces should be selected by default
        And the user should be able to choose the local download directory

    @smoke
    Scenario: Adding normal Account
        Given the user has started the client
        When the user adds the following account:
            | server   | %local_server% |
            | user     | Alice          |
            | password | 1234           |
        Then "Alice" account should be added
        And the add space button should be disabled

    @smoke
    Scenario: Adding multiple accounts
        Given user "Brian" has been created in the server with default attributes
        And user "Alice" has set up a client with default settings
        When the user opens the add-account dialog
        And the user adds the following account:
            | server   | %local_server% |
            | user     | Brian          |
            | password | AaBb2Cc3Dd4    |
        Then "Brian" account should be opened
        And "Alice" account should be added


    Scenario: Adding account with self signed certificate for the first time
        Given the user has started the client
        When the user adds the server "%local_server%"
        And the user accepts the certificate
        Then credentials wizard should be visible
        When the user adds the following account:
            | user     | Alice |
            | password | 1234  |
        Then "Alice" account should be opened

    @smoke
    Scenario: Add space manually from sync connection window
        Given user "Alice" has created folder "simple-folder" in the server
        And user "Brian" has been created in the server with default attributes
        And user "Brian" has created folder "shared-folder" in the server
        And user "Brian" has sent the following resource share invitation:
            | resource        | shared-folder |
            | sharee          | Alice         |
            | permissionsRole | Editor        |
        And the user has started the client
        And the user has entered the following account information:
            | server   | %local_server% |
            | user     | Alice          |
            | password | 1234           |
        When the user selects manual sync folder option in advanced section
        And the user syncs the "Personal" space
        Then the folder "simple-folder" should exist on the file system
        When the user syncs the another space "Shares"
        Then the folder "shared-folder" should exist on the file system


    Scenario: Check for suffix when sync path exists
        Given the user has created folder "%app_name%" in the default home path
        And the user has started the client
        And the user has entered the following account information:
            | server | %local_server% |
        When the user adds the following user credentials:
            | user     | Alice |
            | password | 1234  |
        And the user opens the advanced configuration
        Then the default local sync path should contain "%home%/%app_name% (2)" in the configuration wizard

    @smoke
    Scenario: Re-add an account
        Given user "Alice" has created folder "large-folder" in the server
        And user "Alice" has uploaded file with content "test content" to "testFile.txt" in the server
        And user "Alice" has set up a client with default settings
        And the user has removed the connection for user "Alice"
        When the user opens the add-account dialog
        And the user adds the following account:
            | server   | %local_server% |
            | user     | Alice          |
            | password | 1234           |
        Then "Alice" account should be added
        And the folder "large-folder" should exist on the file system
        And the file "testFile.txt" should exist on the file system
